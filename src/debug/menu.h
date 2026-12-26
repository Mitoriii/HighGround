#pragma once

#include <windows.h>

struct IDirect3DDevice9;

namespace swrots::debug {

// The port's overlay on the game window, drawn with Dear ImGui: the console (Shift + the key left of
// 1). The Characters menu is not drawn here: it is a screen of the game's own (debug/charmenu.h).
//
// Threads: window messages arrive on the process's main thread, the game renders
// on its own. Messages for the overlay are queued and fed to ImGui on the game thread
// when it builds the overlay's frame.

// Whether it is open: it then has the keyboard and the mouse.
bool MenuOpen();

// Window thread, first thing in the game window's procedure. Returns true (with
// `result`) when the overlay consumed the message.
bool MenuWindowMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, LRESULT* result);

// Game thread: the host device was created / is about to be released.
void MenuDeviceCreated(IDirect3DDevice9* device, HWND window);
void MenuDeviceReleasing();

// Game thread, inside a scene, with the window's back buffer as render target 0.
void RenderMenu();

// Game thread, after the frame was presented: runs queued console commands.
void MenuAfterFrame();

} // namespace swrots::debug
