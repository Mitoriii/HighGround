// The launcher's first page: Play when the game is installed, with Uninstall; otherwise Install from the
// player's disc image, with the lightsaber progress bar and the list of files copied.

#include <windows.h>
#include <shellapi.h>

#include <memory>
#include <thread>

#include "core/install.h"
#include "core/log.h"
#include "core/xbe.h"
#include "game/release.h"
#include "launcher/net.h"
#include "launcher/ui.h"

namespace swrots::launcher {

namespace {

enum class Job { None, Install, Uninstall };

Job g_Job = Job::None;
std::unique_ptr<SetupProgress> g_Progress;
std::thread g_Thread;

std::wstring g_Image;                  // the disc image chosen
bool g_ImageFromCommandLine = false;
bool g_StartMenu = true, g_Desktop = false;
UninstallOptions g_Uninstall;

// The last job's outcome, shown until the next one.
std::wstring g_Outcome;
bool g_OutcomeIsError = false;
std::vector<std::wstring> g_OutcomeLog;

std::string g_Release; // the installed game's release, read once
bool g_ReleaseRead = false;

void StartInstall()
{
    g_Outcome.clear();
    g_OutcomeLog.clear();
    g_Progress = std::make_unique<SetupProgress>();
    g_Job = Job::Install;
    g_Ui.locked = true;
    g_Thread = std::thread([image = g_Image] { InstallGame(g_Ui.exeDir, g_Ui.gameData, image, *g_Progress); });
}

void StartUninstall()
{
    g_Outcome.clear();
    g_OutcomeLog.clear();
    g_Progress = std::make_unique<SetupProgress>();
    g_Job = Job::Uninstall;
    g_Ui.locked = true;
    g_Thread = std::thread([options = g_Uninstall] { UninstallGame(g_Ui.exeDir, options, *g_Progress); });
}

// The worker is done: its outcome becomes the page's message.
void FinishJob()
{
    g_Thread.join();
    SetupProgress& p = *g_Progress;
    g_OutcomeLog = p.log;
    if (g_Job == Job::Install) {
        if (p.ok) {
            CreateGameShortcuts(g_Ui.exeDir, g_StartMenu, g_Desktop);
            g_Outcome = L"The game is installed. Have fun!";
            g_OutcomeIsError = false;
            g_Image.clear();
            // The game's emblem is now next to the executable: the window takes it.
            const std::wstring icon = g_Ui.exeDir + L"\\swrots.ico";
            if (HANDLE image = LoadImageW(nullptr, icon.c_str(), IMAGE_ICON, GetSystemMetrics(SM_CXICON),
                    GetSystemMetrics(SM_CYICON), LR_LOADFROMFILE))
                SendMessageW(g_Ui.window, WM_SETICON, ICON_BIG, LPARAM(image));
        } else {
            g_Outcome = p.cancel ? L"The installation was cancelled. Nothing was left behind."
                                 : L"The installation could not finish. " + p.error;
            g_OutcomeIsError = !p.cancel;
        }
    } else {
        g_Outcome = p.ok ? L"The game is uninstalled." : p.error;
        g_OutcomeIsError = !p.ok;
    }
    g_ReleaseRead = false;
    g_Progress.reset();
    g_Job = Job::None;
    g_Ui.locked = false;
}

// How the last installation or removal ended: a line under the page's title, and its steps at the bottom.
void Outcome()
{
    if (g_Outcome.empty())
        return;
    ImGui::PushStyleColor(ImGuiCol_Text, g_OutcomeIsError ? colour::kBad : colour::kGood);
    ImGui::TextWrapped("%s", Utf8(g_Outcome).c_str());
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(0, S(4)));
}

void OutcomeLog()
{
    if (g_Outcome.empty() || g_OutcomeLog.empty())
        return;
    ImGui::Dummy(ImVec2(0, S(8)));
    ImGui::PushFont(g_Ui.caption);
    MutedText("What was done:");
    ImGui::PopFont();
    LogBox("outcome-log", g_OutcomeLog, ImVec2(0, std::max(S(110), ImGui::GetContentRegionAvail().y - S(4))));
}

void Running()
{
    SetupProgress& p = *g_Progress;
    const bool installing = g_Job == Job::Install;
    PageTitle(installing ? "Installing" : "Uninstalling",
        installing ? "The game's files are being copied from your disc image." : nullptr);
    std::wstring status;
    std::vector<std::wstring> log;
    {
        std::lock_guard<std::mutex> g(p.lock);
        status = p.status;
        log = p.log;
    }
    const uint64_t total = p.total, done = p.done;
    const float fraction = total ? float(double(done) / double(total)) : 0.0f;

    ImGui::Dummy(ImVec2(0, S(10)));
    SaberBar(fraction, ImVec2(ImGui::GetContentRegionAvail().x, S(72)));
    ImGui::PushFont(g_Ui.bold);
    if (total && installing)
        ImGui::Text("%.0f%%   (%.2f of %.2f GB)", 100.0 * fraction, done / 1e9, total / 1e9);
    else if (total)
        ImGui::Text("%.0f%%", 100.0 * fraction);
    else
        ImGui::TextUnformatted(" ");
    ImGui::PopFont();
    // The step, and under it the file being copied.
    const size_t newline = status.find(L'\n');
    ImGui::TextUnformatted(Utf8(status.substr(0, newline)).c_str());
    MutedText(newline == std::wstring::npos ? " " : Utf8(status.substr(newline + 1)).c_str());

    const float buttons = ImGui::GetFrameHeightWithSpacing() + S(6);
    LogBox("log", log, ImVec2(0, std::max(S(120), ImGui::GetContentRegionAvail().y - buttons)));
    if (installing) {
        ImGui::BeginDisabled(p.cancel);
        if (ImGui::Button(p.cancel ? "Stopping..." : "Cancel", ImVec2(S(150), 0)))
            p.cancel = true;
        ImGui::EndDisabled();
    }
    if (p.finished)
        FinishJob();
}

void UninstallDialog()
{
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(S(560), 0));
    if (!ImGui::BeginPopupModal("Uninstall the game", nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoResize))
        return;
    ImGui::TextWrapped("The game's files (the GameData folder, about 2.5 GB) are deleted. Your disc image is not "
                       "touched. What else do you want to remove?");
    ImGui::Dummy(ImVec2(0, S(4)));
    ImGui::Checkbox("Cache (rebuilt when the game needs it)", &g_Uninstall.cache);
    ImGui::Checkbox("Start menu and desktop shortcuts, and the game's icon", &g_Uninstall.shortcuts);
    ImGui::Checkbox("Saved games", &g_Uninstall.saves);
    ImGui::Checkbox("Settings and key bindings (settings.ini, controls.ini)", &g_Uninstall.settings);
    ImGui::Checkbox("Mods (the mods folder and the launcher's list)", &g_Uninstall.mods);
    ImGui::Checkbox("Logs and screenshots", &g_Uninstall.logs);
    ImGui::Dummy(ImVec2(0, S(4)));
    ImGui::PushFont(g_Ui.caption);
    MutedText("HighGround itself (swrots.exe, core.dll) stays, so you can install again. To remove it too, delete its "
              "folder afterwards.");
    // The line is always there, so the buttons do not move under the pointer.
    ImGui::PushStyleColor(ImGuiCol_Text, colour::kBad);
    ImGui::TextUnformatted(g_Uninstall.saves ? "Your saved games will be deleted for good." : " ");
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, S(6)));
    if (DangerButton("Uninstall", ImVec2(S(150), 0))) {
        ImGui::CloseCurrentPopup();
        StartUninstall();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(S(150), 0)) || CancelPressed())
        ImGui::CloseCurrentPopup();
    ImGui::SetItemDefaultFocus();
    ImGui::EndPopup();
}

void Installed()
{
    if (!g_ReleaseRead) {
        g_ReleaseRead = true;
        g_Release.clear();
        XbeFile xbe;
        std::string error;
        game::Release release;
        if (xbe.Load(g_Ui.gameData + L"\\default.xbe", error) && game::FindRelease(xbe.Md5Hex(), &release))
            g_Release = game::ReleaseName(release);
    }
    PageTitle("Play", "Star Wars: Episode III - Revenge of the Sith");
    Outcome();

    ImGui::PushStyleColor(ImGuiCol_ChildBg, colour::kCard);
    if (BeginPanel("game", ImVec2(0, 0), ImVec2(S(18), S(14)), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY)) {
        if (g_Release.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, colour::kBad);
            ImGui::TextWrapped("The installed game files are not a release HighGround supports. Uninstall, then install "
                               "again from your disc image.");
            ImGui::PopStyleColor();
        } else {
            ImGui::Text("Release: %s", g_Release.c_str());
        }
        ImGui::PushFont(g_Ui.caption);
        MutedText(("Game files: " + Utf8(g_Ui.gameData)).c_str());
        ImGui::PopFont();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::Dummy(ImVec2(0, S(14)));
    ImGui::BeginDisabled(g_Release.empty());
    ImGui::PushFont(g_Ui.title);
    if (AccentButton("PLAY", ImVec2(S(300), S(76))))
        g_Ui.play = true;
    ImGui::PopFont();
    ImGui::EndDisabled();
    if (ImGui::IsWindowAppearing())
        ImGui::SetKeyboardFocusHere(-1);
    ImGui::SetItemDefaultFocus();
    ImGui::PushFont(g_Ui.caption);
    MutedText("Mods and settings take effect when the game starts. A shortcut to \"swrots.exe --play\" starts the game "
              "without this window.");
    ImGui::PopFont();

    ImGui::Dummy(ImVec2(0, S(14)));
    if (ImGui::Button("Open the game's folder"))
        ShellExecuteW(g_Ui.window, L"open", g_Ui.exeDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    ImGui::SameLine();
    if (ImGui::Button("Uninstall...")) {
        g_Uninstall = UninstallOptions();
        ImGui::OpenPopup("Uninstall the game");
    }
    UninstallDialog();
    OutcomeLog();
}

void NotInstalled()
{
    if (!g_ImageFromCommandLine) {
        g_ImageFromCommandLine = true;
        g_Image = g_Ui.installImage;
    }
    PageTitle("Install", "The game is not installed yet.");
    Outcome();
    ImGui::TextWrapped("HighGround needs the game's files from your own copy of Star Wars: Episode III - Revenge of the "
                       "Sith for Xbox: an .iso or .xiso disc image, or a .7z, .zip or .rar archive containing one. The "
                       "North American and the PAL releases are supported.");
    ImGui::TextWrapped("The files are copied into the GameData folder next to swrots.exe (about 2.5 GB; an archive "
                       "needs as much again while it is unpacked). Your disc image is only read.");

    SectionTitle("1. Your disc image");
    if (ImGui::Button("Choose the disc image...")) {
        const std::wstring chosen = ChooseDiscImage(g_Ui.window);
        if (!chosen.empty())
            g_Image = chosen;
    }
    if (ImGui::IsWindowAppearing())
        ImGui::SetKeyboardFocusHere(-1);
    ImGui::SameLine();
    if (g_Image.empty())
        MutedText("No file chosen");
    else
        ImGui::TextWrapped("%s", Utf8(g_Image).c_str());

    SectionTitle("2. Shortcuts");
    ImGui::Checkbox("Add the game to the Start menu", &g_StartMenu);
    ImGui::Checkbox("Add a shortcut to the desktop", &g_Desktop);

    SectionTitle("3. Install");
    ImGui::BeginDisabled(g_Image.empty());
    ImGui::PushFont(g_Ui.bold);
    if (AccentButton("Install", ImVec2(S(220), S(48))))
        StartInstall();
    ImGui::PopFont();
    ImGui::EndDisabled();
    OutcomeLog();
}

} // namespace

bool PlayPageBusy() { return g_Job != Job::None; }

void PlayPageStop()
{
    if (g_Job == Job::None)
        return;
    if (g_Job == Job::Install)
        g_Progress->cancel = true;
    g_Ui.page = 0; // where the job is shown, and ended once its worker is done
}

void PlayPage()
{
    if (g_Job != Job::None)
        Running();
    else if (GameInstalled(g_Ui.gameData))
        Installed();
    else
        NotInstalled();
}

} // namespace swrots::launcher
