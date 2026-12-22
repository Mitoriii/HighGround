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

// The launch arguments that carry the player's profile into the next start (saving it first): the main menu after a
// duel keeps it. Empty without one (a start from Default_Xbox.cfg).
std::string ProfileSessionArguments();

} // namespace swrots::game
