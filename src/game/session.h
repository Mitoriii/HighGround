#pragma once

#include <cstdint>
#include <string>

namespace swrots::game {

// Whether the game is paused (its pause menu).
bool GamePaused();
// The game's own time in milliseconds: it stands still while the game is paused (the port's timers in fights,
// so a pause holds them). GameTimeFrame each frame.
uint64_t GameTime();
void GameTimeFrame();
// The time since the running mission started, in milliseconds, without its pauses (its cutscenes count; the game's speed
// does not change it); -1 in the menus and in Versus. A restarted mission starts again from 0.
int64_t MissionTime();

// Saves the player's profile for the next start (cache\persist.tmp), with the controller and memory unit in use;
// false without one (a start from Default_Xbox.cfg, before the menus).
bool SaveProfileForStart(int& controller, int& memoryUnit);

// The name of the profile loaded now (typed at New Game, 10 characters at most); empty without one. Online, the host's.
std::wstring LoadedProfileName();

// The launch arguments that carry the player's profile into the next start (saving it first): the main menu after a
// duel keeps it. Empty without one (a start from Default_Xbox.cfg).
std::string ProfileSessionArguments();

} // namespace swrots::game
