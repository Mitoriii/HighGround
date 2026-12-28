#pragma once

namespace swrots::game {

// The Controller screen (the main menu's and the pause menu's Settings): with a PlayStation controller
// (input::PlayStationPrompts), the game's own PlayStation 2 picture and layout in it instead of the Xbox
// ones; with the keyboard and mouse, the keys and what they do.
// At every boot, after the image is loaded.
void InstallControllerScreen();

} // namespace swrots::game
