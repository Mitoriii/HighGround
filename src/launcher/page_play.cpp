// The launcher's first page: Play when the game is installed, with Uninstall; otherwise Install from the
// player's disc image, with the lightsaber progress bar and the list of files copied.

#include <windows.h>
#include <shellapi.h>

#include <memory>
#include <thread>

#include "core/install.h"
#include "core/joinlink.h"
#include "core/log.h"
#include "core/xbe.h"
#include "game/release.h"
#include "launcher/lang.h"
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
bool g_StartMenu = !StartedByRecompLauncher(), g_Desktop = false;
UninstallOptions g_Uninstall;

// The last job's outcome, shown until the next one.
std::wstring g_Outcome;
bool g_OutcomeIsError = false;
std::vector<std::wstring> g_OutcomeLog;

std::string g_Release; // the installed game's release, read once
bool g_European = false; // it is the European one, the only one with voices in several languages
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
            RegisterJoinLinks();
            g_Outcome = Tw("The game is installed. Have fun!");
            g_OutcomeIsError = false;
            g_Image.clear();
            // The game's emblem is now next to the executable: the window takes it.
            const std::wstring icon = g_Ui.exeDir + L"\\swrots.ico";
            if (HANDLE image = LoadImageW(nullptr, icon.c_str(), IMAGE_ICON, GetSystemMetrics(SM_CXICON),
                    GetSystemMetrics(SM_CYICON), LR_LOADFROMFILE))
                SendMessageW(g_Ui.window, WM_SETICON, ICON_BIG, LPARAM(image));
        } else {
            g_Outcome = p.cancel ? Tw("The installation was cancelled. Nothing was left behind.")
                                 : Tw("The installation could not finish. {0}", { p.error });
            g_OutcomeIsError = !p.cancel;
        }
    } else {
        g_Outcome = p.ok ? Tw("The game is uninstalled.") : p.error;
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
    MutedText(T("What was done:"));
    ImGui::PopFont();
    LogBox("outcome-log", g_OutcomeLog, ImVec2(0, std::max(S(110), ImGui::GetContentRegionAvail().y - S(4))));
}

void Running()
{
    SetupProgress& p = *g_Progress;
    const bool installing = g_Job == Job::Install;
    PageTitle(installing ? T("Installing") : T("Uninstalling"),
        installing ? T("The game's files are being copied from your disc image.") : nullptr);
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
        ImGui::TextUnformatted(Tf("{0}%   ({1} of {2} GB)", { NumberText(100.0 * fraction, 0), NumberText(done / 1e9, 2), NumberText(total / 1e9, 2) }).c_str());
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
        if (ImGui::Button(Label(p.cancel ? "Stopping..." : "Cancel", "cancel").c_str(), ImVec2(S(150), 0)))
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
    if (!ImGui::BeginPopupModal(Label("Uninstall the game", "uninstall").c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoResize))
        return;
    ImGui::TextWrapped("%s", T("The game's files (the GameData folder, about 2.5 GB) are deleted. Your disc image is not "
                             "touched. What else do you want to remove?"));
    ImGui::Dummy(ImVec2(0, S(4)));
    ImGui::Checkbox(Label("Cache (rebuilt when the game needs it)", "cache").c_str(), &g_Uninstall.cache);
    ImGui::Checkbox(Label("Start menu and desktop shortcuts, and the game's icon", "shortcuts").c_str(), &g_Uninstall.shortcuts);
    ImGui::Checkbox(Label("Saved games", "saves").c_str(), &g_Uninstall.saves);
    ImGui::Checkbox(Label("Settings and key bindings (settings.ini, controls.ini)", "settings").c_str(), &g_Uninstall.settings);
    ImGui::Checkbox(Label("Mods (the mods folder and the launcher's list)", "mods").c_str(), &g_Uninstall.mods);
    ImGui::Checkbox(Label("Logs and screenshots", "logs").c_str(), &g_Uninstall.logs);
    ImGui::Dummy(ImVec2(0, S(4)));
    ImGui::PushFont(g_Ui.caption);
    MutedText(T("HighGround itself (swrots.exe, core.dll) stays, so you can install again. To remove it too, delete its "
                "folder afterwards."));
    // The line is always there, so the buttons do not move under the pointer.
    ImGui::PushStyleColor(ImGuiCol_Text, colour::kBad);
    ImGui::TextUnformatted(g_Uninstall.saves ? T("Your saved games will be deleted for good.") : " ");
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, S(6)));
    if (DangerButton(T("Uninstall"), ImVec2(S(150), 0))) {
        ImGui::CloseCurrentPopup();
        StartUninstall();
    }
    ImGui::SameLine();
    if (ImGui::Button(T("Cancel"), ImVec2(S(150), 0)) || CancelPressed())
        ImGui::CloseCurrentPopup();
    ImGui::SetItemDefaultFocus();
    ImGui::EndPopup();
}

// The installed game's release, read once.
void ReadRelease()
{
    if (!g_ReleaseRead) {
        g_ReleaseRead = true;
        g_Release.clear();
        g_European = false;
        XbeFile xbe;
        std::string error;
        game::Release release;
        if (xbe.Load(g_Ui.gameData + L"\\default.xbe", error) && game::FindRelease(xbe.Md5Hex(), &release)) {
            g_Release = game::ReleaseName(release);
            g_European = release == game::Release::Europe;
        }
    }
}

void Installed()
{
    ReadRelease();
    PageTitle(T("Play"), T("Star Wars: Episode III - Revenge of the Sith"));
    Outcome();

    ImGui::PushStyleColor(ImGuiCol_ChildBg, colour::kCard);
    if (BeginPanel("game", ImVec2(0, 0), ImVec2(S(18), S(14)), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY)) {
        if (g_Release.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, colour::kBad);
            ImGui::TextWrapped("%s", T("The installed game files are not a release HighGround supports. Uninstall, then "
                                     "install again from your disc image."));
            ImGui::PopStyleColor();
        } else {
            ImGui::TextUnformatted(Tf("Release: {0}", { g_Release }).c_str());
        }
        ImGui::PushFont(g_Ui.caption);
        MutedText(Tf("Game files: {0}", { Utf8(g_Ui.gameData) }).c_str());
        ImGui::PopFont();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::Dummy(ImVec2(0, S(14)));
    ImGui::BeginDisabled(g_Release.empty());
    ImGui::PushFont(g_Ui.title);
    if (AccentButton(Label("PLAY", "play").c_str(), ImVec2(S(300), S(76)))) {
        g_Ui.join.clear();
        g_Ui.save.clear();
        g_Ui.play = true;
    }
    ImGui::PopFont();
    ImGui::EndDisabled();
    if (ImGui::IsWindowAppearing())
        ImGui::SetKeyboardFocusHere(-1);
    ImGui::SetItemDefaultFocus();
    ImGui::PushFont(g_Ui.caption);
    MutedText(T("Mods and settings take effect when the game starts. A shortcut to \"swrots.exe --play\" starts the game "
                "without this window."));
    ImGui::PopFont();

    ImGui::Dummy(ImVec2(0, S(14)));
    if (ImGui::Button(T("Open the game's folder")))
        ShellExecuteW(g_Ui.window, L"open", g_Ui.exeDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    ImGui::SameLine();
    if (ImGui::Button(T("Uninstall..."))) {
        g_Uninstall = UninstallOptions();
        ImGui::OpenPopup("###uninstall");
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
    PageTitle(T("Install"), T("The game is not installed yet."));
    Outcome();
    ImGui::TextWrapped("%s", T("HighGround needs the game's files from your own copy of Star Wars: Episode III - Revenge of "
                             "the Sith for Xbox: an .iso or .xiso disc image, or a .7z, .zip or .rar archive containing "
                             "one. The North American and the PAL releases are supported."));
    ImGui::TextWrapped("%s", T("The files are copied into the GameData folder next to swrots.exe (about 2.5 GB; an archive "
                             "needs as much again while it is unpacked). Your disc image is only read."));

    SectionTitle(T("1. Your disc image"));
    if (ImGui::Button(T("Choose the disc image..."))) {
        const std::wstring chosen = ChooseDiscImage(g_Ui.window);
        if (!chosen.empty())
            g_Image = chosen;
    }
    if (ImGui::IsWindowAppearing())
        ImGui::SetKeyboardFocusHere(-1);
    ImGui::SameLine();
    if (g_Image.empty())
        MutedText(T("No file chosen"));
    else
        ImGui::TextWrapped("%s", Utf8(g_Image).c_str());

    SectionTitle(T("2. Shortcuts"));
    ImGui::Checkbox(Label("Add the game to the Start menu", "startmenu").c_str(), &g_StartMenu);
    ImGui::Checkbox(Label("Add a shortcut to the desktop", "desktop").c_str(), &g_Desktop);

    SectionTitle(T("3. Install"));
    ImGui::BeginDisabled(g_Image.empty());
    ImGui::PushFont(g_Ui.bold);
    if (AccentButton(T("Install"), ImVec2(S(220), S(48))))
        StartInstall();
    ImGui::PopFont();
    ImGui::EndDisabled();
    OutcomeLog();
}

} // namespace

bool PlayPageBusy() { return g_Job != Job::None; }

bool PlayPageReady()
{
    if (g_Job != Job::None || !GameInstalled(g_Ui.gameData))
        return false;
    ReadRelease();
    return !g_Release.empty();
}

bool GameHasLanguages()
{
    ReadRelease();
    return g_European;
}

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
