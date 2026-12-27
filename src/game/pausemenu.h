#pragma once

namespace swrots::game {

// A row of the port's own in the game's pause menu, under Quit Mission: Characters. It is there only while `shown`
// answers true (the cheats are on and a story character is played) and the level has the Characters screen
// (charscreen.h), which it opens. At every boot, after the image is loaded and after InstallMenus.
void InstallPauseMenu(bool (*shown)());
// Chooses the row as A does on it (the pause menu is up). False while it is not offered.
bool ChooseCharactersRow();

} // namespace swrots::game
