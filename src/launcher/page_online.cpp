// The launcher's Online page: the public rooms (the game's own lobby client, net/lobby.h: its thread asks for the
// list, only while this page is shown), each with Join and Copy code, and a field to join with a room code. Join
// starts the game with that code (`swrots.exe --play --join=<code>`).
// A room's web link (core/joinlink.h) is asked about here, then joined the same way.
// The rooms' names, hosts and codes come from the network: shown as plain text, cut, never as a format.

#include <windows.h>

#include <algorithm>
#include <cfloat>

#include "core/joinlink.h"
#include "core/log.h"
#include "core/saves.h"
#include "launcher/lang.h"
#include "launcher/ui.h"
#include "net/lobby.h"
#include "net/transport.h"

namespace swrots::launcher {

namespace {

constexpr size_t kMostRooms = 200; // (what the lobby keeps)
constexpr ULONGLONG kCopiedMs = 2000;

char g_Code[48] = "";        // the code typed or pasted
std::string g_CodeRead;      // what g_CodeGood was worked out for
bool g_CodeGood = false;
std::string g_Copied;        // the code last copied, and when
ULONGLONG g_CopiedAt = 0;

bool GoodCode(const std::string& code)
{
    net::Endpoint a, b;
    return net::ReadRoomCode(code, 0, a, b);
}

// A code as its 15 characters, in capitals.
std::string PlainCode(const std::string& code)
{
    std::string plain;
    for (char c : code)
        if (c >= 'a' && c <= 'z')
            plain += char(c - 'a' + 'A');
        else if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
            plain += c;
    return plain;
}

// As the game shows it: XXXXX-XXXXX-XXXXX.
std::string ShownCode(const std::string& plain)
{
    return plain.size() == 15 ? plain.substr(0, 5) + "-" + plain.substr(5, 5) + "-" + plain.substr(10) : plain;
}

// A text from the network: printable ASCII, at most `most` characters.
std::string Shown(const std::string& text, size_t most)
{
    std::string out;
    for (char c : text)
        if (c >= 0x20 && c < 0x7F && out.size() < most)
            out += c;
    return out;
}

std::string g_AskFor;            // the room to join once the player has chosen a saved game (empty: nothing asked)
std::vector<SavedGame> g_Saves;  // to choose from

void JoinWith(const std::string& plainCode, const std::wstring& save)
{
    g_Ui.join = plainCode;
    g_Ui.save = save;
    g_Ui.play = true;
    LOG_INFO("Launcher: joining the room %s%s", g_Ui.join.c_str(), save.empty() ? "" : " with the chosen saved game");
}

// Whether there is a saved game (looked for once a second): online play needs one.
bool HasSave()
{
    static ULONGLONG at = 0;
    static bool has = false;
    if (!at || GetTickCount64() - at > 1000) {
        has = !ListSavedGames(g_Ui.exeDir + L"\\saves").empty();
        at = GetTickCount64();
    }
    return has;
}

// With several saved games, the player chooses first (SaveDialog); the only one is loaded by itself.
void Join(const std::string& code)
{
    g_Saves = ListSavedGames(g_Ui.exeDir + L"\\saves");
    if (g_Saves.empty()) // (the buttons are off then: its last one deleted just now)
        return;
    if (g_Saves.size() > 1)
        g_AskFor = PlainCode(code);
    else
        JoinWith(PlainCode(code), std::wstring());
}

std::string Utf8(const std::wstring& text)
{
    std::string out(size_t(WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr)), 0);
    WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), out.data(), int(out.size()), nullptr, nullptr);
    return out;
}

// As the game's font shows it.
std::wstring Capitals(std::wstring name)
{
    CharUpperBuffW(name.data(), DWORD(name.size()));
    return name;
}

// When it was last saved, as Windows writes a date and a time.
std::string SavedAt(const FILETIME& written)
{
    SYSTEMTIME utc, local;
    wchar_t date[64] = L"", time[64] = L"";
    if (!FileTimeToSystemTime(&written, &utc) || !SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local))
        return {};
    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &local, nullptr, date, int(std::size(date)), nullptr);
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &local, nullptr, time, int(std::size(time)));
    return Utf8(std::wstring(date) + L"  " + time);
}

void SaveDialog()
{
    if (!g_AskFor.empty() && !ImGui::IsPopupOpen("###choosesave"))
        ImGui::OpenPopup("###choosesave");
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(S(480), 0));
    if (!ImGui::BeginPopupModal(Label("Choose your save", "choosesave").c_str(), nullptr,
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoResize))
        return;
    bool close = g_AskFor.empty();
    ImGui::TextWrapped("%s", T("Which save do you want to use to join the room?"));
    ImGui::Dummy(ImVec2(0, S(4)));
    // each save a button as wide as the window: its name, and at the right when it was last saved
    const float row = S(40);
    const float spacing = ImGui::GetStyle().ItemSpacing.y;
    const float height = (row + spacing) * float(std::min<size_t>(g_Saves.size(), 6));
    if (ImGui::BeginChild("saves", ImVec2(0, height), ImGuiChildFlags_NavFlattened)) {
        for (size_t i = 0; i < g_Saves.size(); ++i) {
            const SavedGame& save = g_Saves[i];
            ImGui::PushID(int(i));
            if (ImGui::Button("##save", ImVec2(-FLT_MIN, row)) && !close) {
                JoinWith(g_AskFor, save.folder);
                close = true;
            }
            if (i == 0)
                ImGui::SetItemDefaultFocus();
            const ImVec2 low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
            const float y = low.y + (row - ImGui::GetTextLineHeight()) * 0.5f;
            const std::string name = save.name.empty() ? "?" : Utf8(Capitals(save.name)), when = SavedAt(save.written);
            ImDrawList* draw = ImGui::GetWindowDrawList();
            draw->AddText(ImVec2(low.x + S(14), y), colour::kText, name.c_str());
            draw->AddText(ImVec2(high.x - S(14) - ImGui::CalcTextSize(when.c_str()).x, y), colour::kMuted, when.c_str());
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    ImGui::Dummy(ImVec2(0, S(4)));
    if (ImGui::Button(T("Cancel"), ImVec2(S(140), 0)) || CancelPressed())
        close = true;
    if (close) {
        g_AskFor.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

std::string g_LinkCode; // the room of the link being asked about, empty when the link is a wrong one

// Whether the game is already running (looked for once a second): it cannot be sent into another room.
bool Running()
{
    static ULONGLONG at = 0;
    static bool running = false;
    if (!at || GetTickCount64() - at > 1000) {
        running = GameRunning(g_Ui.exeDir);
        at = GetTickCount64();
    }
    return running;
}

// A web link never joins by itself: any page can open one, and joining tells the host this PC's address.
void LinkDialog(bool installed)
{
    const bool open = ImGui::IsPopupOpen("###joinlink");
    if (g_Ui.link && (open || !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))) {
        g_Ui.link = false;
        net::NetworkInit(); // (a code for the same home network is read with this PC's own address)
        g_LinkCode = GoodCode(g_Ui.linkCode) ? g_Ui.linkCode : std::string();
        LOG_INFO("Launcher: a room link was opened (%s)", g_LinkCode.empty() ? "not a right one" : g_LinkCode.c_str());
        if (!open)
            ImGui::OpenPopup("###joinlink");
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(S(480), 0));
    const bool good = !g_LinkCode.empty();
    if (!ImGui::BeginPopupModal(Label(good ? "Join this room?" : "Room link", "joinlink").c_str(), nullptr,
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoResize))
        return;
    const char* problem = nullptr;
    if (!good)
        problem = T("This link does not work. Ask for a new one.");
    else if (!installed)
        problem = T("Install the game first (the Install page): then you can join a room.");
    else if (Running())
        problem = T("The game is already open. Close it, then press Join.");
    else if (!HasSave())
        problem = T("Create a save in the game first to play online.");
    if (good) {
        ImGui::TextWrapped("%s", T("You opened a link to this room:"));
        ImGui::PushFont(g_Ui.title);
        ImGui::TextUnformatted(ShownCode(g_LinkCode).c_str());
        ImGui::PopFont();
        MutedText(T("Join only if you trust where the link comes from."));
    }
    if (problem) {
        ImGui::PushStyleColor(ImGuiCol_Text, colour::kBad);
        ImGui::TextWrapped("%s", problem);
        ImGui::PopStyleColor();
    }
    ImGui::Dummy(ImVec2(0, S(4)));
    if (good) {
        ImGui::BeginDisabled(problem != nullptr);
        if (AccentButton(Label("Join", "joinlinkbutton").c_str(), ImVec2(S(150), 0))) {
            ImGui::CloseCurrentPopup();
            Join(g_LinkCode);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
    }
    if (ImGui::Button(T("Cancel"), ImVec2(S(150), 0)) || CancelPressed())
        ImGui::CloseCurrentPopup();
    ImGui::SetItemDefaultFocus(); // (not Join: the window may come up while the player is typing)
    ImGui::EndPopup();
}

void Cell(const std::string& text, ImU32 tint)
{
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, tint);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopStyleColor();
}

void Rooms(const std::vector<net::PublicRoom>& rooms, bool ready, float height)
{
    if (!ImGui::BeginTable("rooms", 7, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY,
            ImVec2(0, height)))
        return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn(T("Room"), ImGuiTableColumnFlags_WidthStretch, 1.5f);
    ImGui::TableSetupColumn(T("Host"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn(T("Mode"), ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn(T("Players"), ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn(T("Version"), ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn(T("Code"), ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn("##actions", ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableHeadersRow();
    // the buttons keep one width whatever they say
    const float pad = ImGui::GetStyle().FramePadding.x * 2.0f;
    const float joinWidth = std::max(ImGui::CalcTextSize(T("Join")).x, ImGui::CalcTextSize(T("Full")).x) + pad;
    const float copyWidth = std::max(ImGui::CalcTextSize(T("Copy code")).x, ImGui::CalcTextSize(T("Copied")).x) + pad;
    const std::string mine = net::GameVersion();
    for (const net::PublicRoom& room : rooms) {
        const bool full = room.players >= room.slots;
        const ImU32 tint = full ? colour::kMuted : colour::kText;
        ImGui::PushID(room.code.c_str());
        ImGui::TableNextRow();
        Cell(Shown(room.name, 24), tint);
        Cell(Shown(room.host, 16), tint);
        Cell(room.mode == "VERSUS" ? T("Versus") : room.mode == "COOPERATIVE" ? T("Cooperative") : Shown(room.mode, 16), tint);
        Cell(std::to_string(std::clamp(room.players, 0, 9)) + "/" + std::to_string(std::clamp(room.slots, 0, 9)), tint);
        // the host's version of HighGround: another than this one's is refused by the host
        const bool differs = !room.version.empty() && room.version != mine;
        Cell(room.version.empty() ? "-" : Shown(room.version, 24), differs && !full ? colour::kBad : tint);
        if (differs && ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", Tf("You have version {0}. Both players need the same version.", { mine }).c_str());
        Cell(ShownCode(room.code), tint);
        ImGui::TableNextColumn();
        ImGui::BeginDisabled(full || !ready);
        if (AccentButton(Label(full ? "Full" : "Join", "join").c_str(), ImVec2(joinWidth, 0)))
            Join(room.code);
        ImGui::EndDisabled();
        if (full && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", T("This room already has its two players."));
        ImGui::SameLine();
        const bool copied = g_Copied == room.code && GetTickCount64() - g_CopiedAt < kCopiedMs;
        if (ImGui::Button(Label(copied ? "Copied" : "Copy code", "copy").c_str(), ImVec2(copyWidth, 0))) {
            ImGui::SetClipboardText(ShownCode(room.code).c_str());
            g_Copied = room.code;
            g_CopiedAt = GetTickCount64();
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
}

} // namespace

void OnlinePage()
{
    net::LobbyWantList(); // (asked for every 5 s while this is called)
    std::vector<net::PublicRoom> rooms;
    std::string status;
    net::LobbyRooms(rooms, status);
    rooms.erase(std::remove_if(rooms.begin(), rooms.end(), [](const net::PublicRoom& r) { return !GoodCode(r.code); }),
        rooms.end());
    std::stable_partition(rooms.begin(), rooms.end(), [](const net::PublicRoom& r) { return r.players < r.slots; });
    if (rooms.size() > kMostRooms)
        rooms.resize(kMostRooms);
    const bool installed = PlayPageReady(), ready = installed && HasSave();

    PageTitle(T("Online"), T("The public rooms open right now. Join starts the game and takes you into the room."));
    if (!ready) {
        ImGui::PushStyleColor(ImGuiCol_Text, colour::kBad);
        ImGui::TextWrapped("%s", installed ? T("Create a save in the game first to play online.") :
            T("Install the game first (the Install page): then you can join a room."));
        ImGui::PopStyleColor();
    }
    const bool searching = status.rfind("SEARCHING", 0) == 0;
    const bool noServer = status == "NO LOBBY SERVER";
    const bool failed = !status.empty() && !searching && !noServer;
    ImGui::BeginDisabled(noServer || searching || net::LobbyRefreshing());
    if (ImGui::Button(Label(failed ? "Try again" : "Refresh", "refresh").c_str(), ImVec2(S(150), 0)))
        net::LobbyRefresh();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    if (searching)
        MutedText(T("Searching for rooms..."));
    else if (status.empty())
        MutedText(T("The list refreshes by itself every few seconds."));
    else
        ImGui::NewLine();
    ImGui::Dummy(ImVec2(0, S(4)));

    // the list, or why there is none; under it the code field
    const float below = ImGui::GetFrameHeightWithSpacing() * 2.0f + ImGui::GetTextLineHeightWithSpacing() * 2.0f + S(20);
    const float height = std::max(S(120), ImGui::GetContentRegionAvail().y - below);
    if (!rooms.empty()) {
        Rooms(rooms, ready, height);
    } else {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, colour::kCard);
        if (BeginPanel("none", ImVec2(0, height), ImVec2(S(18), S(14)), ImGuiChildFlags_Borders)) {
            if (searching) {
                MutedText(T("Searching for rooms..."));
            } else if (noServer) {
                ImGui::TextWrapped("%s", T("Public rooms are not available."));
            } else if (failed) {
                ImGui::PushStyleColor(ImGuiCol_Text, colour::kBad);
                ImGui::TextWrapped("%s", T("The list of rooms cannot be reached. Check your connection."));
                ImGui::PopStyleColor();
                MutedText(T("A friend's room code still works below."));
            } else {
                ImGui::TextWrapped("%s", T("No public rooms right now."));
                MutedText(T("To open one: in the game, Online, Host Game."));
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
    }

    SectionTitle(T("Join with a room code"));
    ImGui::SetNextItemWidth(S(280));
    const bool enter = ImGui::InputTextWithHint("##code", "XXXXX-XXXXX-XXXXX", g_Code, sizeof g_Code,
        ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_EnterReturnsTrue);
    if (g_CodeRead != g_Code) {
        g_CodeRead = g_Code;
        g_CodeGood = GoodCode(g_CodeRead);
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!ready || !g_CodeGood);
    if (AccentButton(Label("Join", "joincode").c_str(), ImVec2(S(150), 0)) || (enter && ready && g_CodeGood))
        Join(g_CodeRead);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    if (!g_CodeGood && PlainCode(g_CodeRead).size() >= 15)
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(colour::kBad), "%s", T("This room code is not right."));
    else
        MutedText(T("The host's game shows it (Ctrl+V pastes)."));
    LinkDialog(installed);
    SaveDialog();
}

} // namespace swrots::launcher
