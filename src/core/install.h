#pragma once
// Game setup: fills GameData\ from the player's own disc image, and removes it again.
//
// Accepts an Xbox disc image (.iso: an XISO, or a full Redump-style image),
// an archive containing one (.7z/.zip/.rar, unpacked with Windows' built-in
// tar.exe), or the folder a disc image was extracted to. The game files are extracted to GameData\, the executable is
// checked against the supported release, and the game's icon is created.
// The launcher (src/launcher) runs these on a worker thread and shows their progress.

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace swrots {

// A setup's progress, shared between its worker thread and whoever shows it.
struct SetupProgress {
    std::mutex lock;                  // guards status and log
    std::wstring status;              // the current step (a second line names the file being copied)
    std::vector<std::wstring> log;    // one line per step and per file copied
    std::atomic<uint64_t> done = 0, total = 0;
    std::atomic<bool> cancel = false; // set by the owner to stop an installation
    std::atomic<bool> finished = false;
    bool ok = false;                  // read once finished
    bool wrongImage = false;          // `error` is about the image the player chose, not this PC (--prepare: wrong-input)
    std::wstring error;

    void SetStatus(const std::wstring& s);
    void Log(const std::wstring& line);
};

// Whether `gameData` holds the game (its default.xbe).
bool GameInstalled(const std::wstring& gameData);

// Asks the player for their disc image; empty when they cancel.
std::wstring ChooseDiscImage(HWND owner);

// Installs the game files from `image` into `gameData` and writes the game's icon. Sets p.ok or p.error,
// then p.finished; p.cancel stops it (nothing is left behind).
void InstallGame(const std::wstring& exeDir, const std::wstring& gameData, const std::wstring& image, SetupProgress& p);

// Start menu and desktop shortcuts to this executable, with the game's icon.
void CreateGameShortcuts(const std::wstring& exeDir, bool startMenu, bool desktop);

// What an uninstall removes besides the game files (GameData\).
struct UninstallOptions {
    bool cache = true;     // cache\ (shaders, pictures made from the game's files) and the launcher's downloads
    bool shortcuts = true; // the Start menu and desktop shortcuts, swrots.ico
    bool saves = false;    // the saves folder
    bool settings = false; // settings.ini and controls.ini
    bool mods = false;     // mods\ and the launcher's list of installed mods
    bool logs = false;     // logs\, screenshots\ and other files the game wrote for the player
};

// Removes the game files and what `options` names. Sets p.ok or p.error, then p.finished.
void UninstallGame(const std::wstring& exeDir, const UninstallOptions& options, SetupProgress& p);

// The same setup without a window or questions, for launchers (`swrots.exe --prepare --install=<image or folder>`):
// prints `progress <0-1> <text>` lines on standard output, `progress 1 Already built` when GameData is
// already installed (the image is then not needed), and `wrong-input game <reason>` when the image is not the
// supported release. Returns the process exit code: 0 when the game files are installed.
int PrepareGameData(const std::wstring& exeDir, const std::wstring& gameData, const std::wstring& imagePath);

} // namespace swrots
