#pragma once

#include <string>

namespace swrots::game {

// Recomp Achievements (RecompLauncher): the port tells the launcher what the player has done, and the launcher
// does the rest (the unlock, its toast, the leaderboards). Started outside RecompLauncher nothing is sent.
// See docs/achievements.md for the list and what fires each event.

// At every start of the game (after the image is loaded): the hooks on the game's own mission end, bonus
// mission and profile load, and the map this start runs. `saves` is where the port keeps the bonus missions
// already cleared (achievements.ini).
void InstallAchievements(const std::wstring& saves);
// Each frame: what the profile and a duel show.
void AchievementsFrame();
// The cheats were turned on (the console's /helpusobi 1): its own event, and nothing after it is ranked.
void AchievementsCheatsOn();
// The developer menu was used: nothing after it is ranked.
void AchievementsDeveloperMenu();
} // namespace swrots::game
