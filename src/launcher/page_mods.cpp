// The launcher's Mods page: the approved mods of the HighGround-mods catalogue to browse and install, what
// is installed, and how to make or share a mod. The work is done by launcher/mods.cpp.

#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>

#include "launcher/mods.h"
#include "launcher/net.h"
#include "launcher/ui.h"

namespace swrots::launcher {

namespace {

const wchar_t* const kCatalogue = L"https://raw.githubusercontent.com/Mitoriii/HighGround-mods/main/mods.json";
const wchar_t* const kRepository = L"https://github.com/Mitoriii/HighGround-mods";
const wchar_t* const kGuide = L"https://github.com/Mitoriii/HighGround/tree/main/docs/modding";

bool g_Started = false;
uint64_t g_Seen = 0;
ModsSnapshot g_Mods;
char g_Search[64] = "";
int g_Category = 0; // 0 All, then kModCategories
int g_Sort = 0;     // 0 Featured, 1 Recently added, 2 Name
std::string g_ConfirmRemove; // the mod asked about

struct Picture {
    IDirect3DTexture9* texture;
    int width, height;
};
std::map<std::string, Picture> g_Pictures;

void Start()
{
    if (g_Started)
        return;
    g_Started = true;
    // [Launcher] ModCatalogue in settings.ini names another catalogue: an https address on GitHub, or a
    // mods.json on this PC (to try a catalogue before publishing it).
    wchar_t source[1024] = {};
    GetPrivateProfileStringW(L"Launcher", L"ModCatalogue", L"", source, DWORD(std::size(source)), g_Ui.ini.c_str());
    ModsStart(g_Ui.exeDir, source[0] ? source : kCatalogue);
    ModsRefreshCatalogue();
}

// Decoded pictures become textures (managed: they survive a device reset).
void TakePictures()
{
    ModPicture picture;
    for (int budget = 4; budget > 0 && ModsTakePicture(picture); --budget) {
        IDirect3DTexture9* texture = nullptr;
        if (FAILED(g_Ui.device->CreateTexture(UINT(picture.width), UINT(picture.height), 1, 0, D3DFMT_A8R8G8B8,
                D3DPOOL_MANAGED, &texture, nullptr)))
            continue;
        D3DLOCKED_RECT locked;
        if (SUCCEEDED(texture->LockRect(0, &locked, nullptr, 0))) {
            for (int y = 0; y < picture.height; ++y) {
                auto* row = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(locked.pBits) + y * locked.Pitch);
                for (int x = 0; x < picture.width; ++x)
                    row[x] = picture.pixels[size_t(y) * picture.width + x] | 0xFF000000u;
            }
            texture->UnlockRect(0);
        }
        auto found = g_Pictures.find(picture.key);
        if (found != g_Pictures.end())
            found->second.texture->Release();
        g_Pictures[picture.key] = { texture, picture.width, picture.height };
    }
}

// The mod's picture filling a 16:9 frame (cut at the sides or at the top and bottom), or its initial.
void Preview(const std::string& key, const std::string& name, float width)
{
    const ImVec2 size(width, std::floor(width * 9.0f / 16.0f));
    const ImVec2 at = ImGui::GetCursorScreenPos(), end(at.x + size.x, at.y + size.y);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const auto found = g_Pictures.find(key);
    if (found != g_Pictures.end()) {
        const float shape = float(found->second.width) / float(found->second.height), frame = 16.0f / 9.0f;
        ImVec2 uv0(0, 0), uv1(1, 1);
        if (shape > frame) {
            const float keep = frame / shape;
            uv0.x = (1.0f - keep) * 0.5f;
            uv1.x = 1.0f - uv0.x;
        } else {
            const float keep = shape / frame;
            uv0.y = (1.0f - keep) * 0.5f;
            uv1.y = 1.0f - uv0.y;
        }
        draw->AddImageRounded(ImTextureID(intptr_t(found->second.texture)), at, end, uv0, uv1, IM_COL32_WHITE, S(6));
    } else {
        draw->AddRectFilled(at, end, IM_COL32(26, 36, 60, 255), S(6));
        char initial[2] = { name.empty() ? '?' : char(toupper(static_cast<unsigned char>(name[0]))), 0 };
        if (static_cast<unsigned char>(initial[0]) >= 0x80)
            initial[0] = '?';
        ImGui::PushFont(g_Ui.title);
        const ImVec2 text = ImGui::CalcTextSize(initial);
        draw->AddText(ImVec2(at.x + (size.x - text.x) * 0.5f, at.y + (size.y - text.y) * 0.5f), IM_COL32(70, 92, 140, 255), initial);
        ImGui::PopFont();
    }
    ImGui::Dummy(size);
}

std::string SizeText(uint64_t bytes)
{
    char text[32];
    if (bytes >= 1 << 20)
        snprintf(text, sizeof text, "%.1f MB", bytes / 1048576.0);
    else
        snprintf(text, sizeof text, "%llu KB", (unsigned long long)((bytes + 1023) / 1024));
    return text;
}

std::string Lowered(std::string text)
{
    for (char& c : text)
        c = char(tolower(static_cast<unsigned char>(c)));
    return text;
}

const ModInfo* FindInstalled(const std::string& id)
{
    for (const ModInfo& mod : g_Mods.installed)
        if (mod.id == id)
            return &mod;
    return nullptr;
}

const ModInfo* FindCatalogue(const std::string& id)
{
    for (const ModInfo& mod : g_Mods.catalogue)
        if (mod.id == id)
            return &mod;
    return nullptr;
}

// --- Browse -------------------------------------------------------------------------------------------------

void Card(const ModInfo& mod, float width, float height, bool busy)
{
    ImGui::PushID(mod.id.c_str());
    ImGui::PushStyleColor(ImGuiCol_ChildBg, colour::kCard);
    if (BeginPanel("card", ImVec2(width, height), ImVec2(S(12), S(12)), ImGuiChildFlags_Borders,
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        const float inner = ImGui::GetContentRegionAvail().x;
        Preview("catalogue:" + mod.id, mod.name, inner);
        ImGui::PushFont(g_Ui.bold);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + inner - S(86));
        ImGui::TextUnformatted(mod.name.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
        ImGui::SameLine(inner - S(74));
        Badge("Approved", colour::kGood);
        ImGui::PushFont(g_Ui.caption);
        MutedText(("by " + mod.author + "   v" + mod.version).c_str());
        std::string facts = mod.category;
        if (mod.size)
            facts += "   " + SizeText(mod.size);
        if (!mod.added.empty())
            facts += "   " + mod.added;
        MutedText(facts.c_str());
        ImGui::PopFont();

        // The description takes the whole lines that fit above the button; the rest is in a tooltip.
        const float button = ImGui::GetFrameHeight(), line = ImGui::GetTextLineHeight();
        const float room = ImGui::GetContentRegionAvail().y - button - ImGui::GetStyle().ItemSpacing.y;
        const float lines = std::max(1.0f, std::floor(room / line));
        const bool cut = ImGui::CalcTextSize(mod.description.c_str(), nullptr, false, inner).y > lines * line + 1.0f;
        if (ImGui::BeginChild("description", ImVec2(0, lines * line), ImGuiChildFlags_None,
                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav))
            ImGui::TextWrapped("%s", mod.description.c_str());
        ImGui::EndChild();
        if (cut && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
            ImGui::SetNextWindowSize(ImVec2(S(420), 0));
            ImGui::BeginTooltip();
            ImGui::TextWrapped("%s", mod.description.c_str());
            ImGui::EndTooltip();
        }
        ImGui::SetCursorPosY(ImGui::GetWindowHeight() - ImGui::GetStyle().WindowPadding.y - button);

        const ModInfo* installed = FindInstalled(mod.id);
        ImGui::BeginDisabled(busy);
        if (!installed) {
            if (AccentButton("Install", ImVec2(-FLT_MIN, 0)))
                ModsInstall(mod);
        } else if (installed->version != mod.version) {
            if (AccentButton(("Update to v" + mod.version).c_str(), ImVec2(-FLT_MIN, 0)))
                ModsInstall(mod);
        } else {
            if (ImGui::Button("Installed  -  Remove", ImVec2(-FLT_MIN, 0)))
                g_ConfirmRemove = mod.id;
        }
        ImGui::EndDisabled();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopID();
}

void Browse(bool busy)
{
    ImGui::SetNextItemWidth(S(240));
    ImGui::InputTextWithHint("##search", "Search mods...", g_Search, sizeof g_Search);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(S(150));
    if (ImGui::BeginCombo("##category", g_Category ? kModCategories[g_Category - 1] : "All categories")) {
        if (ImGui::Selectable("All categories", g_Category == 0))
            g_Category = 0;
        for (int i = 0; i < int(std::size(kModCategories)); ++i)
            if (ImGui::Selectable(kModCategories[i], g_Category == i + 1))
                g_Category = i + 1;
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(S(170));
    static const char* const kSorts[] = { "Featured first", "Recently added", "By name" };
    ImGui::Combo("##sort", &g_Sort, kSorts, 3);
    ImGui::SameLine();
    ImGui::BeginDisabled(busy);
    if (ImGui::Button("Refresh"))
        ModsRefreshCatalogue();
    ImGui::EndDisabled();

    if (!g_Mods.catalogueNote.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, g_Mods.catalogueLoaded ? colour::kMuted : colour::kBad);
        ImGui::TextWrapped("%s", Utf8(g_Mods.catalogueNote).c_str());
        ImGui::PopStyleColor();
    }
    if (!g_Mods.catalogueLoaded) {
        if (g_Mods.catalogueNote.empty())
            MutedText("Loading the list of mods...");
        else
            MutedText("The list of approved mods comes from the HighGround-mods repository on GitHub. Mods you already "
                      "have can still be installed from a file, on the Installed tab.");
        return;
    }

    // What the search and the category keep, in the chosen order.
    std::vector<const ModInfo*> shown;
    const std::string search = Lowered(g_Search);
    for (const ModInfo& mod : g_Mods.catalogue) {
        if (g_Category && mod.category != kModCategories[g_Category - 1])
            continue;
        if (!search.empty() && Lowered(mod.name + " " + mod.author + " " + mod.description).find(search) == std::string::npos)
            continue;
        shown.push_back(&mod);
    }
    std::stable_sort(shown.begin(), shown.end(), [](const ModInfo* a, const ModInfo* b) {
        if (g_Sort == 2)
            return _stricmp(a->name.c_str(), b->name.c_str()) < 0;
        if (g_Sort == 0 && a->featured != b->featured)
            return a->featured;
        return a->added > b->added; // dates as YYYY-MM-DD: newest first
    });
    if (shown.empty()) {
        MutedText(g_Mods.catalogue.empty() ? "No mod has been approved yet. Yours could be the first: see \"Make or share "
                                             "a mod\"."
                                           : "No mod matches.");
        return;
    }

    if (ImGui::BeginChild("cards", ImVec2(0, 0))) {
        const float gap = S(14), available = ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ScrollbarSize;
        const int columns = std::max(1, int((available + gap) / (S(248) + gap)));
        const float width = std::floor((available - gap * float(columns - 1)) / float(columns));
        const float height = std::floor((width - S(24)) * 9.0f / 16.0f) + S(214);
        for (size_t i = 0; i < shown.size(); ++i) {
            if (i % size_t(columns))
                ImGui::SameLine(0, gap);
            Card(*shown[i], width, height, busy);
        }
    }
    ImGui::EndChild();
}

// --- Installed ----------------------------------------------------------------------------------------------

std::wstring ChooseZip()
{
    wchar_t file[MAX_PATH] = {};
    OPENFILENAMEW ofn = { sizeof(ofn) };
    ofn.hwndOwner = g_Ui.window;
    ofn.lpstrTitle = L"Choose a mod";
    ofn.lpstrFilter = L"Mods (*.zip)\0*.zip\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&ofn) ? std::wstring(file) : std::wstring();
}

void InstalledTab(bool busy)
{
    ImGui::BeginDisabled(busy);
    if (AccentButton("Install a mod from a file...")) {
        const std::wstring zip = ChooseZip();
        if (!zip.empty())
            ModsInstallFile(zip);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Open the mods folder")) {
        const std::wstring folder = g_Ui.exeDir + L"\\mods";
        CreateDirectoryW(folder.c_str(), nullptr);
        ShellExecuteW(g_Ui.window, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(busy);
    if (ImGui::Button("Look again"))
        ModsRescan();
    ImGui::EndDisabled();
    ImGui::PushFont(g_Ui.caption);
    MutedText("A mod from a file has not been checked by anyone: install only what you trust. The launcher never "
              "installs programs or scripts, only game data.");
    ImGui::PopFont();

    if (ImGui::BeginChild("installed", ImVec2(0, 0))) {
        if (g_Mods.installed.empty())
            MutedText("No mod is installed through the launcher.");
        for (const ModInfo& mod : g_Mods.installed) {
            ImGui::PushID(mod.id.c_str());
            ImGui::PushStyleColor(ImGuiCol_ChildBg, colour::kCard);
            const float thumb = S(150);
            if (BeginPanel("row", ImVec2(-ImGui::GetStyle().ScrollbarSize, std::floor(thumb * 9.0f / 16.0f) + S(20)),
                    ImVec2(S(12), S(10)), ImGuiChildFlags_Borders,
                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
                Preview("installed:" + mod.id, mod.name, thumb);
                ImGui::SameLine(0, S(14));
                ImGui::BeginGroup();
                ImGui::PushFont(g_Ui.bold);
                ImGui::TextUnformatted(mod.name.c_str());
                ImGui::PopFont();
                ImGui::SameLine();
                if (mod.approved)
                    Badge("Approved", colour::kGood);
                else
                    Badge("From a file", colour::kMuted);
                ImGui::PushFont(g_Ui.caption);
                char facts[200];
                snprintf(facts, sizeof facts, "by %s   v%s   %s   %d file%s%s%s", mod.author.c_str(), mod.version.c_str(),
                    mod.category.c_str(), int(mod.files.size()), mod.files.size() == 1 ? "" : "s",
                    mod.added.empty() ? "" : "   installed ", mod.added.c_str());
                MutedText(facts);
                ImGui::PopFont();
                const ModInfo* listed = FindCatalogue(mod.id);
                ImGui::BeginDisabled(busy);
                if (listed && listed->version != mod.version) {
                    if (AccentButton(("Update to v" + listed->version).c_str()))
                        ModsInstall(*listed);
                    ImGui::SameLine();
                }
                if (ImGui::Button("Remove"))
                    g_ConfirmRemove = mod.id;
                ImGui::EndDisabled();
                ImGui::EndGroup();
            }
            ImGui::EndChild();
            ImGui::PopStyleColor();
            ImGui::PopID();
        }
        if (g_Mods.looseFiles) {
            ImGui::Dummy(ImVec2(0, S(6)));
            char text[200];
            snprintf(text, sizeof text, "%d other file%s in the mods folder %s not installed by the launcher (your own "
                                        "mods). The launcher leaves them alone.",
                g_Mods.looseFiles, g_Mods.looseFiles == 1 ? "" : "s", g_Mods.looseFiles == 1 ? "was" : "were");
            MutedText(text);
        }
    }
    ImGui::EndChild();
}

// --- How to -------------------------------------------------------------------------------------------------

void HowTo()
{
    if (!ImGui::BeginChild("howto", ImVec2(0, 0)))
        return ImGui::EndChild();
    SectionTitle("What a mod is");
    ImGui::TextWrapped("The game reads any file in the mods folder in place of its own file of the same name and folder: "
                       "characters, maps, textures, sounds, text. A mod is a .zip that holds those files laid out as in "
                       "the mods folder, a mod.json that describes it, and a picture:");
    if (ImGui::BeginTable("layout", 2, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("file", ImGuiTableColumnFlags_WidthFixed, S(190));
        ImGui::TableSetupColumn("what", ImGuiTableColumnFlags_WidthStretch);
        static const char* const kRows[][2] = {
            { "mod.json", "{ \"id\": \"my-mod\", \"name\": \"My mod\", \"version\": \"1.0\", \"author\": \"You\", "
                          "\"category\": \"Characters\", \"description\": \"What it changes.\" }" },
            { "preview.jpg", "A 16:9 picture shown in this list (optional; preview.png works too)." },
            { "characters\\..., maps\\...", "The mod's files, in the folders they have in the mods folder." },
        };
        for (const auto& row : kRows) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(row[0]);
            ImGui::TableNextColumn();
            ImGui::TextWrapped("%s", row[1]);
        }
        ImGui::EndTable();
    }
    ImGui::TextWrapped("Categories: Gameplay, Characters, Maps, Skins, Audio, Other. The id is 2 to 48 lowercase letters, "
                       "digits, '-' or '_', and never changes between versions.");

    SectionTitle("Installing");
    ImGui::TextWrapped("Installing copies the mod's files into the mods folder; removing it deletes exactly those files. "
                       "Two mods that change the same file cannot be installed together. Mods take effect the next time "
                       "the game starts.");

    SectionTitle("Sharing");
    ImGui::TextWrapped("Approved mods are listed in the HighGround-mods repository on GitHub. To propose yours, open a "
                       "\"Submit a mod\" issue there with the .zip and a picture. Once it has been looked at and "
                       "approved, it appears on the Browse tab for everyone, with its SHA-256 so the launcher installs "
                       "exactly the file that was approved.");
    ImGui::Dummy(ImVec2(0, S(4)));
    if (AccentButton("Open HighGround-mods"))
        ShellExecuteW(g_Ui.window, L"open", kRepository, nullptr, nullptr, SW_SHOWNORMAL);
    ImGui::SameLine();
    if (ImGui::Button("Open the modding guide"))
        ShellExecuteW(g_Ui.window, L"open", kGuide, nullptr, nullptr, SW_SHOWNORMAL);
    ImGui::EndChild();
}

void RemoveDialog()
{
    if (!g_ConfirmRemove.empty() && !ImGui::IsPopupOpen("Remove the mod"))
        ImGui::OpenPopup("Remove the mod");
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(S(460), 0));
    if (!ImGui::BeginPopupModal("Remove the mod", nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoResize))
        return;
    const ModInfo* mod = FindInstalled(g_ConfirmRemove);
    bool close = !mod;
    if (mod) {
        ImGui::TextWrapped("Remove \"%s\"? The %d file%s it brought into the mods folder will be deleted.", mod->name.c_str(),
            int(mod->files.size()), mod->files.size() == 1 ? "" : "s");
        ImGui::Dummy(ImVec2(0, S(6)));
        if (DangerButton("Remove", ImVec2(S(140), 0))) {
            ModsRemove(mod->id);
            close = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(S(140), 0)) || CancelPressed())
            close = true;
        ImGui::SetItemDefaultFocus();
    }
    if (close) {
        g_ConfirmRemove.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

} // namespace

void ModsPage()
{
    Start();
    TakePictures();
    if (g_Seen != ModsRevision()) {
        g_Seen = ModsRevision();
        g_Mods = ModsRead();
    }
    const std::wstring activity = ModsActivity();
    const bool busy = !activity.empty();

    PageTitle("Mods");
    // One line, always there so the page does not jump: what is running, or how the last request ended.
    if (busy) {
        const float progress = ModsProgress();
        ImGui::TextUnformatted(Utf8(activity).c_str());
        if (progress >= 0.0f) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Cancel"))
                ModsCancel();
            SaberBar(progress, ImVec2(ImGui::GetContentRegionAvail().x, S(30)));
        }
    } else if (!g_Mods.message.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, g_Mods.messageIsError ? colour::kBad : colour::kGood);
        ImGui::TextWrapped("%s", Utf8(g_Mods.message).c_str());
        ImGui::PopStyleColor();
    } else {
        MutedText("Mods replace or add game files. They take effect the next time the game starts.");
    }

    if (ImGui::BeginTabBar("mods")) {
        if (ImGui::BeginTabItem("Browse")) {
            Browse(busy);
            ImGui::EndTabItem();
        }
        char installed[48];
        snprintf(installed, sizeof installed, "Installed (%d)###installed", int(g_Mods.installed.size()));
        if (ImGui::BeginTabItem(installed)) {
            InstalledTab(busy);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Make or share a mod")) {
            HowTo();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    RemoveDialog();
}

void ModsPageClose()
{
    if (g_Started)
        ModsStop();
    for (auto& picture : g_Pictures)
        picture.second.texture->Release();
    g_Pictures.clear();
}

} // namespace swrots::launcher
