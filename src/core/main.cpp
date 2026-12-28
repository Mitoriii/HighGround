// core.dll entry: maps the game into the address range reserved by
// swrots.exe, wires it to the native runtime, and starts it.

#include <windows.h>
#include <shellapi.h>

#include <cstdlib>
#include <cstring>
#include <exception>
#include <string>
#include <thread>

#include "audio/audio.h"
#include "core/crash.h"
#include "core/icon.h"
#include "core/install.h"
#include "core/joinlink.h"
#include "launcher/launcher.h"
#include "core/log.h"
#include "core/patch.h"
#include "core/settings.h"
#include "core/window.h"
#include "core/xbe.h"
#include "d3d/recorder.h"
#include "debug/charmenu.h"
#include "debug/console.h"
#include "debug/menu.h"
#include "game/achievements.h"
#include "game/aliases.h"
#include "game/characters.h"
#include "game/charscreen.h"
#include "game/classsetup.h"
#include "game/borrowedmoves.h"
#include "game/customchars.h"
#include "game/custommaps.h"
#include "game/devmap.h"
#include "game/devoptions.h"
#include "game/fixes.h"
#include "game/freecam.h"
#include "game/frontend.h"
#include "game/onlinemenu.h"
#include "game/menus.h"
#include "game/controllerscreen.h"
#include "game/prompts.h"
#include "game/pausemenu.h"
#include "game/quitmenu.h"
#include "game/skipmovie.h"
#include "game/game.h"
#include "game/resources.h"
#include "game/roster.h"
#include "game/versus.h"
#include "game/weaponsounds.h"
#include "game/widescreen.h"
#include "d3d/d3d.h"
#include "input/controls.h"
#include "kernel/kernel.h"
#include "kernel/mm.h"
#include "kernel/reboot.h"
#include "kernel/sched.h"
#include "net/duelstate.h"
#include "net/props.h"
#include "net/rollback.h"
#include "net/session.h"
#include "xapi/xapi.h"
#include "version.h"

namespace swrots {

static XbeFile g_Xbe;

// The system the game runs on, for bug reports: Windows' version, or Wine's (Proton, Linux, macOS), and
// the CPU.
static void LogSystem()
{
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    using WineVersion = const char*(__cdecl*)();
    using WineHost = void(__cdecl*)(const char** sysname, const char** release);
    auto wineVersion = ntdll ? reinterpret_cast<WineVersion>(GetProcAddress(ntdll, "wine_get_version")) : nullptr;
    auto wineBuild = ntdll ? reinterpret_cast<WineVersion>(GetProcAddress(ntdll, "wine_get_build_id")) : nullptr;
    auto wineHost = ntdll ? reinterpret_cast<WineHost>(GetProcAddress(ntdll, "wine_get_host_version")) : nullptr;
    if (wineVersion) {
        const char* sysname = "?";
        const char* release = "?";
        if (wineHost)
            wineHost(&sysname, &release);
        LOG_INFO("System: Wine %s (%s) on %s %s", wineVersion(), wineBuild ? wineBuild() : "?", sysname, release);
    } else {
        using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
        auto rtlGetVersion = ntdll ? reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion")) : nullptr;
        OSVERSIONINFOW v = { sizeof(v) };
        if (rtlGetVersion && rtlGetVersion(&v) == 0)
            LOG_INFO("System: Windows %lu.%lu build %lu", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber);
    }
    wchar_t cpu[128] = {};
    DWORD size = sizeof(cpu);
    RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString",
        RRF_RT_REG_SZ, nullptr, cpu, &size);
    SYSTEM_INFO si = {};
    GetNativeSystemInfo(&si);
    LOG_INFO("System: %ls, %lu logical cores", cpu[0] ? cpu : L"unknown CPU", si.dwNumberOfProcessors);
}

static std::wstring ExeDirectory()
{
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring s = path;
    return s.substr(0, s.find_last_of(L"\\/"));
}

// e_lfanew pointing at the saved PE headers (see PrepareImageRange).
static LONG g_PeLfanew = 0;

// Once per process: makes the game's address range writable and moves this process's PE
// headers out of the way of the XBE header.
static void PrepareImageRange(void* reserveBase, unsigned reserveSize)
{
    uint32_t reserveEnd = uint32_t(uintptr_t(reserveBase)) + reserveSize;
    MEMORY_BASIC_INFORMATION mbi;
    VirtualQuery(reinterpret_cast<void*>(game::kImageBase), &mbi, sizeof(mbi));
    if (uintptr_t(mbi.AllocationBase) != game::kImageBase || reserveEnd < game::kImageEnd)
        Fatal("The game's address range is not reserved (swrots.exe is damaged or was relocated).");

    uint8_t* base = reinterpret_cast<uint8_t*>(game::kImageBase);
    SIZE_T size = game::kImageEnd - game::kImageBase;
    DWORD old;
    if (!VirtualProtect(base, reserveEnd - game::kImageBase, PAGE_EXECUTE_READWRITE, &old))
        Fatal("Could not make the game image writable (%lu)", GetLastError());

    // Windows keeps reading this process's PE headers (e.g. the default stack
    // size for new threads), but the game needs its XBE header at the same
    // address. Save the PE headers in the unused tail of the reserved range and
    // leave just enough at 0x10000 -- 'MZ' and e_lfanew -- to reach them. Both
    // fields overlay parts of the XBE header the game never reads.
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    uint32_t peHeaderSize = nt->OptionalHeader.SizeOfHeaders;
    uint8_t* peCopy = reinterpret_cast<uint8_t*>(game::kPeHeaderCopy);
    if (game::kPeHeaderCopy + peHeaderSize > reserveEnd)
        Fatal("PE header copy does not fit in the reserved range");
    std::memcpy(peCopy, base, peHeaderSize);
    g_PeLfanew = LONG(game::kPeHeaderCopy - game::kImageBase) + dos->e_lfanew;
    (void)size;
}

// Each boot: copies the XBE into its link-time addresses, inside this process's image, as
// the Xbox loads it fresh when the game reboots.
static void LoadGameImage()
{
    uint8_t* base = reinterpret_cast<uint8_t*>(game::kImageBase);
    std::memset(base, 0, game::kImageEnd - game::kImageBase);

    const XbeHeader& h = g_Xbe.Header();
    std::memcpy(base, g_Xbe.Bytes().data(), h.SizeOfHeaders);
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    dos->e_magic = IMAGE_DOS_SIGNATURE;
    dos->e_lfanew = g_PeLfanew;

    auto* sections = reinterpret_cast<XbeSectionHeader*>(uintptr_t(h.SectionHeadersAddress));
    for (uint32_t i = 0; i < h.NumberOfSections; ++i) {
        XbeSectionHeader& s = sections[i];
        std::memcpy(reinterpret_cast<void*>(uintptr_t(s.VirtualAddress)), g_Xbe.RawSectionData(s), s.RawSize);
        s.SectionReferenceCount = (s.Flags & kXbeSectionPreload) ? 1 : 0;
        LOG_DEBUG("Section %-10s %08X-%08X", g_Xbe.SectionName(s).c_str(), s.VirtualAddress, s.VirtualAddress + s.VirtualSize);
    }
}

// The XBE entry point (mainCRTStartup) takes no arguments and does a plain RET;
// it starts the real main thread and returns.
static void __stdcall StartXbeEntry(void* entry)
{
    reinterpret_cast<void(__cdecl*)()>(entry)();
}

// What each boot of the game needs from settings.ini and the folders.
struct BootConfig {
    kernel::Paths paths;
    std::wstring dumpDir;
    bool debugDisplays = false;
    bool logResources = false;
};
static BootConfig g_Boot;

// Starts the game image (already loaded): wires it to the runtime and runs its entry point.
// On the first boot and after each in-process reboot (kernel/reboot.cpp).
static void StartGame(const void* launchData)
{
    ResetStubsForBoot(); // the same stubs at the same places at every start (netplay)
    kernel::BootInit(launchData);
    if (kernel::SchedActive()) { // a netplay match's start: the sound model from the start too
        audio::SetDeterministic(true);
        kernel::SetSchedTurnHook(&audio::OnFrame); // its streams move on with the fixed clock, at every turn
    }
    kernel::InstallThunks(g_Xbe.KernelThunkAddress());
    kernel::InstallFsPatches();
    xapi::InstallHooks();
    debug::InstallConsoleHooks();
    game::InstallDevOptions(g_Boot.debugDisplays);
    game::InstallGameFixes();
    game::InstallClassSetup();
    const std::wstring mods = kernel::ModsPath(), cache = kernel::CachePath(); // an online match's own
    game::InstallCustomCharacters(mods, g_Boot.paths.gameData, cache);
    game::InstallBorrowedMoves();
    game::InstallWeaponSounds();
    game::InstallVersus();
    game::InstallRoster();
    game::InstallAnimationAliases();
    game::InstallCharacters();
    game::InstallMenus();
    // The button prompts and the Controller screen load their own pictures through the game (its allocations and file
    // reads): not in a netplay match, where the game must run the same on both PCs (one may play with the keyboard, the
    // other not).
    if (!kernel::SchedActive()) {
        game::InstallPrompts(cache);
        game::InstallControllerScreen();
    }
    game::InstallCustomMaps(mods);
    game::InstallDevMap(g_Boot.paths.gameData, mods);
    game::InstallFrontEnd();
    game::InstallQuitMenu();
    game::InstallSkipMovie();
    game::InstallCharactersScreen();
    game::InstallPauseMenu(&debug::CharactersMenuOffered);
    game::InstallAchievements(g_Boot.paths.saves);
    game::InstallOnlineMenu();
    net::InstallSequenceHold();
    net::InstallProps();
    game::InstallResourceHooks(g_Boot.paths.gameData, mods, cache, g_Boot.dumpDir,
        g_Boot.logResources);
    game::ForgetStaleBindings(g_Boot.paths.cache);
    game::InstallFreeCamera();
    game::InstallWidescreen();
    audio::InitXboxGlobals();

    const XbeHeader& h = g_Xbe.Header();
    uint32_t tlsSize = 0;
    if (h.TlsAddress) {
        auto* tls = reinterpret_cast<const XbeTls*>(uintptr_t(h.TlsAddress));
        tlsSize = 4 + (tls->DataEndAddress - tls->DataStartAddress) + tls->SizeOfZeroFill;
    }
    LOG_INFO("Starting game at %08X", g_Xbe.EntryPoint());
    HANDLE main = kernel::CreateXboxThread(&StartXbeEntry, reinterpret_cast<void*>(uintptr_t(g_Xbe.EntryPoint())),
        nullptr, h.PeStackCommit, tlsSize, false, nullptr);
    if (!main)
        Fatal("Could not start the game thread");
    CloseHandle(main);
}

// In-process reboot, once the old instance's threads are gone.
static void ResetRuntime()
{
    net::ResetRollbackForReboot();
    net::OnlineReboot();
    audio::ResetForReboot();
    d3d::ResetForReboot();
    input::ResetPortsForReboot();
}

static void RebootGame(const void* launchData)
{
    LoadGameImage();
    StartGame(launchData);
}

static void Run(void* reserveBase, unsigned reserveSize, void* contiguousBase, unsigned contiguousSize)
{
    // Real pixels: without this, Windows treats the game as a 96-DPI program on a scaled
    // display and stretches its window (a blurry picture, a smaller fullscreen resolution).
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    std::wstring exeDir = ExeDirectory();
    // The disc image to install from: `--install <image>` or `--install=<image>`.
    std::wstring installImage;
    // The online room to join once the game is up: `--join <code>` or `--join=<code>` (the launcher's Online page).
    std::wstring joinCode;
    // The saved game to join it with: `--save=<its folder's name>` (the launcher asks when there are several).
    std::wstring joinSave;
    // A room's web link, `--link <link>` (core/joinlink.h): always to the launcher, which asks the player first. The link
    // comes from the web and could hold quotes that make more arguments of it: with --link, nothing else on the command
    // line counts, and a link that is not exactly one argument is a wrong one.
    bool link = false;
    std::string linkCode;
    bool prepare = false, play = false, launcher = false;
    {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        link = argv && argc > 1 && wcscmp(argv[1], L"--link") == 0;
        if (link && argc == 3)
            linkCode = LinkRoomCode(argv[2]);
        for (int i = 1; argv && !link && i < argc; ++i) {
            if (wcscmp(argv[i], L"--install") == 0 && i + 1 < argc)
                installImage = argv[++i];
            else if (wcsncmp(argv[i], L"--install=", 10) == 0)
                installImage = argv[i] + 10;
            else if (wcscmp(argv[i], L"--prepare") == 0)
                prepare = true;
            else if (wcscmp(argv[i], L"--play") == 0)
                play = true;
            else if (wcscmp(argv[i], L"--launcher") == 0)
                launcher = true;
            else if (wcscmp(argv[i], L"--join") == 0 && i + 1 < argc)
                joinCode = argv[++i];
            else if (wcsncmp(argv[i], L"--join=", 7) == 0)
                joinCode = argv[i] + 7;
            else if (wcsncmp(argv[i], L"--save=", 7) == 0)
                joinSave = argv[i] + 7;
        }
        LocalFree(argv);
    }
    if (link && GiveLinkToLauncher(linkCode)) // already open: it asks there
        ExitProcess(0);
    // `--prepare`: the first-run setup without a window or questions, for launchers (RecompLauncher's setup
    // step): installs GameData\ from the image and exits, without starting the game. Its own log, so the
    // game's swrots.log and swrots.previous.log are kept.
    if (prepare) {
        CreateDirectoryW((exeDir + L"\\logs").c_str(), nullptr);
        LogInit((exeDir + L"\\logs\\setup.log").c_str(), false);
        LOG_INFO("HighGround %s setup (--prepare)", SWROTS_VERSION);
        ExitProcess(UINT(PrepareGameData(exeDir, exeDir + L"\\GameData", installImage)));
    }
    // Everything lives next to the executable: settings.ini (player settings,
    // plus optional [Mods] and [Debug] sections), the game data extracted from
    // the disc, saves, cache and mods.
    std::wstring ini = exeDir + L"\\settings.ini";
    bool console = GetPrivateProfileIntW(L"Debug", L"Console", 0, ini.c_str()) != 0;
    const std::wstring logDir = exeDir + L"\\logs";
    CreateDirectoryW(logDir.c_str(), nullptr);
    const bool relaunch = !link && wcsstr(GetCommandLineW(), L"--relaunch") != nullptr;
    const std::wstring gameData = exeDir + L"\\GameData";

    // The launcher first (Play / Install, Settings, Mods), unless the game is asked for directly:
    // `swrots.exe --play` (shortcuts that skip the launcher, Steam, other launchers), or the game restarting
    // itself. Without the game's files, --play has nothing to start: the launcher installs them. `--launcher`
    // opens it even with --play (RecompLauncher adds it after --play when the player chose so). The game
    // then runs in a process of its own, so the launcher leaves nothing in its address space; the
    // launcher keeps its own log, so the game's last two (a crash report) are untouched.
    if (!relaunch && (launcher || (!play && joinCode.empty()) || !GameInstalled(gameData))) {
        LogInit((logDir + L"\\launcher.log").c_str(), console);
        LOG_INFO("HighGround %s launcher", SWROTS_VERSION);
        LoadSettings(ini);
        input::LoadControls(exeDir + L"\\controls.ini");
        std::string join;
        std::wstring save;
        if (GameInstalled(gameData))
            RegisterJoinLinks();
        if (!RunLauncher(exeDir, installImage, link ? &linkCode : nullptr, join, save))
            ExitProcess(0);
        LogFlush();
        wchar_t exe[MAX_PATH];
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring command = L"\"" + std::wstring(exe) + L"\" --play";
        if (!join.empty()) // (15 letters and digits: nothing to quote)
            command += L" --join=" + std::wstring(join.begin(), join.end());
        if (!join.empty() && !save.empty()) // (12 hexadecimal digits)
            command += L" --save=" + save;
        STARTUPINFOW si = { sizeof(si) };
        PROCESS_INFORMATION pi;
        if (!CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, 0, nullptr, exeDir.c_str(), &si, &pi))
            Fatal("Could not start the game (%lu)", GetLastError());
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        LogClose();
        ExitProcess(0);
    }

    // One log per session: a new session keeps the last one as swrots.previous.log (so a
    // crash report survives starting the game again); a fallback restart (--relaunch)
    // continues it.
    // Test switch SWROTS_INSTANCE=<name>: a second copy of the game running from the same folder (online tests on one
    // PC) has its own log (swrots.<name>.log) and cache folder (cache.<name>).
    // A copy started while another runs from the same folder (two copies on one PC, e.g. trying online play alone)
    // takes the next free name itself ("2", "3"...): two copies sharing the log, cache and online play's folder
    // break each other (one's match start deletes the other's match folder).
    wchar_t instance[64] = {};
    GetEnvironmentVariableW(L"SWROTS_INSTANCE", instance, 64);
    {
        for (int n = 1; n <= kMostGames; ++n) {
            const std::wstring name = instance[0] ? std::wstring(instance) : (n == 1 ? std::wstring() : std::to_wstring(n));
            HANDLE mutex = CreateMutexW(nullptr, TRUE, GameMutexName(exeDir, name).c_str());
            const bool taken = mutex && GetLastError() == ERROR_ALREADY_EXISTS;
            if (!taken || instance[0]) { // kept for the process's life
                if (!instance[0] && !name.empty()) {
                    wcsncpy_s(instance, name.c_str(), _TRUNCATE);
                    SetEnvironmentVariableW(L"SWROTS_INSTANCE", instance); // for the rest (online play's folders)
                }
                break;
            }
            CloseHandle(mutex);
        }
    }
    const std::wstring suffix = instance[0] ? std::wstring(L".") + instance : std::wstring();
    const std::wstring logPath = logDir + L"\\swrots" + suffix + L".log";
    if (!relaunch)
        MoveFileExW(logPath.c_str(), (logDir + L"\\swrots" + suffix + L".previous.log").c_str(), MOVEFILE_REPLACE_EXISTING);
    LogInit(logPath.c_str(), console, relaunch);
    if (relaunch)
        LOG_INFO("---- The game was restarted to reboot (fallback) ----");
    LOG_INFO("Star Wars: Episode III - Revenge of the Sith (PC) starting, HighGround %s", SWROTS_VERSION);
    LOG_INFO("core.dll at %p", static_cast<void*>(GetModuleHandleW(L"core.dll"))); // fixed for netplay: 60000000
    LogSystem();
    LoadSettings(ini);

    kernel::Paths paths;
    paths.gameData = gameData;
    paths.saves = exeDir + L"\\saves";
    // Test switch SWROTS_TEST_SAVES=<folder>: the save drive is that folder (unattended menu tests never touch the
    // player's saves). Created when missing.
    wchar_t testSaves[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"SWROTS_TEST_SAVES", testSaves, MAX_PATH)) {
        paths.saves = testSaves;
        CreateDirectoryW(testSaves, nullptr);
    }
    paths.cache = exeDir + L"\\cache" + suffix;
    paths.mods = exeDir + L"\\mods";
    paths.logs = logDir;
    LOG_INFO("Game data: %ls", paths.gameData.c_str());
    LOG_INFO("Saves: %ls", paths.saves.c_str());
    LOG_INFO("Cache: %ls", paths.cache.c_str());
    LOG_INFO("Mods: %ls", paths.mods.c_str());
    LoadSettings(exeDir + L"\\settings.ini");
    input::LoadControls(exeDir + L"\\controls.ini");

    std::string error;
    if (!g_Xbe.Load(paths.gameData + L"\\default.xbe", error))
        Fatal("%s\n\nCopy the contents of your Star Wars: Episode III disc into:\n%ls", error.c_str(), paths.gameData.c_str());
    std::string md5 = g_Xbe.Md5Hex();
    game::Release release;
    if (!game::FindRelease(md5, &release))
        Fatal("default.xbe is not a supported release of the game (MD5 %s). Supported: %ls.", md5.c_str(),
            game::kSupportedReleases);
    game::SelectRelease(release);

    PrepareImageRange(reserveBase, reserveSize);
    LoadGameImage();
    kernel::ContiguousInit(contiguousBase, contiguousSize);
    kernel::Init(g_Xbe, paths);
    // The game reboots itself in this process (kernel/reboot.cpp); [Debug] ProcessReboot=1
    // restarts the game process instead, as earlier versions did.
    kernel::SetInProcessReboot(GetPrivateProfileIntW(L"Debug", L"ProcessReboot", 0, ini.c_str()) == 0);
    kernel::SetRebootHandlers({ &ResetRuntime, &RebootGame, &kernel::RelaunchProcess });
    wchar_t rebootEvery[16] = {};
    if (GetEnvironmentVariableW(L"SWROTS_REBOOT_EVERY", rebootEvery, 16)) {
        // Not passed on: a restart that falls back to a new process must not start the test again.
        SetEnvironmentVariableW(L"SWROTS_REBOOT_EVERY", nullptr);
        kernel::StartRebootTest(unsigned(_wtoi(rebootEvery)));
    }
    char commands[8192] = {};
    if (GetEnvironmentVariableA("SWROTS_COMMANDS", commands, sizeof(commands))) {
        // Development aid: "<seconds>:<console command>;..." run that long after the start, for unattended
        // tests of live actions (spawn, saber). Not passed on to a relaunched process.
        SetEnvironmentVariableW(L"SWROTS_COMMANDS", nullptr);
        std::thread([script = std::string(commands)] {
            const auto start = GetTickCount64();
            size_t at = 0;
            while (at < script.size()) {
                size_t end = script.find(';', at);
                if (end == std::string::npos)
                    end = script.size();
                const std::string item = script.substr(at, end - at);
                at = end + 1;
                const size_t colon = item.find(':');
                if (colon == std::string::npos)
                    continue;
                const ULONGLONG due = start + ULONGLONG(atof(item.substr(0, colon).c_str()) * 1000);
                while (GetTickCount64() < due)
                    Sleep(50);
                // (with its slash: as typed in the console, the cheats' rules applying)
                const std::string command = item.substr(colon + 1);
                if (!command.empty() && command[0] == '/')
                    debug::QueueTypedCommand(command);
                else
                    debug::QueueConsoleCommand(command);
            }
        }).detach();
    }
    xapi::EnableSdkTrace(GetPrivateProfileIntW(L"Debug", L"TraceSdk", 0, ini.c_str()) != 0);
    g_Boot.paths = paths;
    if (GetPrivateProfileIntW(L"Mods", L"DumpResources", 0, ini.c_str()))
        g_Boot.dumpDir = exeDir + L"\\dump";
    g_Boot.debugDisplays = GetPrivateProfileIntW(L"Debug", L"DebugDisplays", 0, ini.c_str()) != 0;
    g_Boot.logResources = GetPrivateProfileIntW(L"Debug", L"LogResources", 0, ini.c_str()) != 0;
    wchar_t traceOpen[128] = L"";
    GetPrivateProfileStringW(L"Debug", L"TraceOpen", L"", traceOpen, 128, ini.c_str());
    if (traceOpen[0])
        SetEnvironmentVariableW(L"SWROTS_TRACE_OPEN", traceOpen);
    // The character tools (play as, spawn) need every level's optional moves; normal play keeps the
    // levels as they were (the console's cheats turn them on too, from the next level).
    game::EnableOptionalMoves(GetPrivateProfileIntW(L"Debug", L"OptionalMoves", 0, ini.c_str()) != 0);
    game::SetRestartOnChange(GetPrivateProfileIntW(L"Debug", L"AutoRestart", 1, ini.c_str()) != 0);
    d3d::ConfigureFlightRecorder(GetPrivateProfileIntW(L"Debug", L"FlightRecorder", 0, ini.c_str()) != 0,
        exeDir + L"\\flight");
    d3d::SetScreenshotDirectory(exeDir + L"\\screenshots");
    InstallCrashHandler();

    const Settings& settings = GetSettings();
    CreateMainWindow(g_Xbe);
    CreateGameWindow(settings.fullscreen);
    if (!joinCode.empty() && !relaunch) {
        game::OnlineJoinAtStart(joinCode, joinSave);
        kernel::SkipFirstMovies();
    }
    StartGame(nullptr);

    // Development aid: SWROTS_WATCHDOG=<seconds> dumps every game thread after
    // that long, to see where a stalled game is waiting.
    char watchdog[16];
    if (GetEnvironmentVariableA("SWROTS_WATCHDOG", watchdog, sizeof(watchdog))) {
        DWORD seconds = DWORD(atoi(watchdog));
        CreateThread(nullptr, 0x10000, [](void* p) -> DWORD {
            Sleep(DWORD(uintptr_t(p)) * 1000);
            DumpAllThreads("watchdog");
            return 0;
        }, reinterpret_cast<void*>(uintptr_t(seconds)), 0, nullptr);
    }

    RunMessageLoop();
}

} // namespace swrots

extern "C" __declspec(dllexport) void __cdecl SwrotsMain(void* reserveBase, unsigned reserveSize, void* contiguousBase,
    unsigned contiguousSize)
{
    try {
        swrots::Run(reserveBase, reserveSize, contiguousBase, contiguousSize);
    } catch (const std::exception& e) {
        swrots::Fatal("Startup failed: %s", e.what());
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved)
{
    (void)module;
    (void)reason;
    (void)reserved;
    return TRUE;
}
