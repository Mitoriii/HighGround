#pragma once
// What the launcher's pages share: its window and fonts, colours, and a few widgets.

#include <windows.h>
#include <d3d9.h>

#include <string>
#include <vector>

#include "imgui.h"

namespace swrots::launcher {

struct Ui {
    std::wstring exeDir, gameData, ini;
    std::wstring installImage; // from --install: preselected on the Install page
    HWND window = nullptr;
    IDirect3DDevice9* device = nullptr;
    float scale = 1.0f; // the monitor's DPI / 96
    ImFont* regular = nullptr;
    ImFont* bold = nullptr;
    ImFont* title = nullptr;
    ImFont* caption = nullptr;
    int page = 0;         // 0 Play / Install, 1 Online, 2 Settings, 3 Controls, 4 Mods
    bool play = false;    // start the game and close
    std::string join;     // with it: the room to join (its code's 15 characters), empty for a plain start
    std::wstring save;    // and the saved game to join it with (its folder's name), when there are several
    bool link = false;    // a room's web link was opened: the Online page asks about it when nothing else is asked
    std::string linkCode; // its room code, empty when the link is not a right one
    bool closing = false; // the window was asked to close
    bool locked = false;  // an installation is running: no other page until it ends
};
extern Ui g_Ui;

// 96-DPI units to pixels.
inline float S(float v) { return v * g_Ui.scale; }

namespace colour {
constexpr ImU32 kBackground = IM_COL32(9, 12, 20, 255);
constexpr ImU32 kSidebar = IM_COL32(13, 18, 30, 255);
constexpr ImU32 kCard = IM_COL32(19, 26, 42, 255);
constexpr ImU32 kCardBorder = IM_COL32(38, 50, 76, 255);
constexpr ImU32 kAccent = IM_COL32(58, 150, 255, 255); // the blade's blue
constexpr ImU32 kText = IM_COL32(228, 234, 246, 255);
constexpr ImU32 kMuted = IM_COL32(138, 150, 176, 255);
constexpr ImU32 kGood = IM_COL32(88, 214, 141, 255);
constexpr ImU32 kBad = IM_COL32(255, 107, 107, 255);
} // namespace colour

// Whether RecompLauncher started this program (it sets RECOMPLAUNCHER=1): it installs and updates HighGround, so
// the launcher then offers no update of its own and, unless asked, no shortcuts.
bool StartedByRecompLauncher();

// Buttons in the accent colour (the page's main action), in red (removals), and plain.
bool AccentButton(const char* label, const ImVec2& size = ImVec2(0, 0));
bool DangerButton(const char* label, const ImVec2& size = ImVec2(0, 0));
// A child window with its own padding (set for it alone, not for what is opened inside it). End with
// ImGui::EndChild() whatever it returns.
bool BeginPanel(const char* id, const ImVec2& size, const ImVec2& padding, ImGuiChildFlags flags = 0,
    ImGuiWindowFlags window = 0);
// Esc, or B on a controller: closes a dialog.
bool CancelPressed();
// A page's heading, with an optional line under it.
void PageTitle(const char* title, const char* subtitle = nullptr);
void SectionTitle(const char* title);
void MutedText(const char* text);
// A rounded label ("Approved").
void Badge(const char* text, ImU32 colour);
// The progress bar: a lightsaber whose blue blade grows from the hilt to `fraction` (0-1) of the width.
void SaberBar(float fraction, const ImVec2& size);
void SaberBarClose(); // releases the hilt's texture
// A scrolling list of lines that follows its end.
void LogBox(const char* id, const std::vector<std::wstring>& lines, const ImVec2& size);

// The pages (page_*.cpp).
void PlayPage();
bool PlayPageBusy();  // an installation or removal is running
void PlayPageStop();  // asks it to stop (an installation is cancelled; a removal finishes)
bool PlayPageReady(); // the game is installed, a release the port supports
bool GameHasLanguages(); // the installed game has several languages (the European release: English, Spanish, Italian)
void OnlinePage();
void SettingsPage();
void ControlsPage();
void ModsPage();
void ModsPageClose(); // releases its textures and stops its worker

} // namespace swrots::launcher
