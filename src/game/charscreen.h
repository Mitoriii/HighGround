#pragma once

#include <string>

namespace swrots::game {

// The Characters screen: a screen of the port's own in the game's pause menu, made from the game's Settings screen as
// a level loads (its veils, bars, prompts and font), reached from the pause menu's Characters row. What its rows say
// and do is the Characters menu's (debug/charmenu.cpp), which also reads the controller while the screen is up.

constexpr int kCharactersRows = 11;

struct CharactersRow {
    std::wstring label, value; // value: empty for a row that does something when chosen
    bool enabled = true;       // dimmed when not
};

// At every boot, after the image is loaded and after InstallMenus.
void InstallCharactersScreen();
// The screen's name, as the menus know it.
const char* CharactersScreenName();
// Whether this level has it, and whether it is the menu screen shown now.
bool CharactersScreenLoaded();
bool CharactersScreenUp();
// Whether the pause menu is up, any of its screens.
bool PauseMenuUp();

// What the screen shows (game thread). Nothing is written until ShowCharactersRows(true).
void ShowCharactersRows(bool show);
void SetCharactersRow(int index, const CharactersRow& row);
void SetCharactersStatus(const std::wstring& text, bool error);
void FocusCharactersRow(int index);

// The menus' own sounds: 0 moving, 1 choosing, 2 going back.
void PlayMenuSound(int sound);
// Pauses the game as Start does (player 1). False when the HUD is not there or the pause menu is up already.
bool OpenPauseMenu();
// From the Characters screen back to the pause menu, on the row it was reached from, as B does on the game's screens.
void LeaveCharactersScreen();
// Closes the pause menu and goes on with the game, as Resume Game does.
void ResumeFromPauseMenu();
// Under the pause menu the level is out of focus: shows it sharp, or as the pause has it again. It stays paused.
void ShowPausedLevelSharp(bool sharp);

} // namespace swrots::game
