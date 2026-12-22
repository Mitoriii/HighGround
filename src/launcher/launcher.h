#pragma once
// The launcher: the window swrots.exe opens before the game, with Play / Install, Settings and Mods.
// It is drawn with Dear ImGui on its own Direct3D 9 device, and works with the mouse, the keyboard or a
// controller. The game itself then starts in a new process (`swrots.exe --play`), so nothing of the launcher
// is left in the game's address space.

#include <string>

namespace swrots {

// Shows the launcher until the player starts the game or closes it. `installImage` preselects the disc image
// to install from (`--install <image>`). Returns true when the game is to be started.
bool RunLauncher(const std::wstring& exeDir, const std::wstring& installImage);

} // namespace swrots
