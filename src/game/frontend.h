#pragma once

#include <cstdint>

namespace swrots::game {

// The port's hooks on the front end's own screens: the Versus character select (its scrolling
// strip of heads, roster.h) and Select Arena (the custom maps, custommaps.h, and the duel's launch on the one chosen).
// At every boot, after the image is loaded.
void InstallFrontEnd();

// The screen the front end last switched to (its name's key, MenuKey; 0 none yet this start).
uint32_t LastShellScreen();
// The child screen (a screen's part, as the pause screen's game over) the front end last switched to.
uint32_t LastShellChildScreen();
// The arena screen's cursor put on one of the open arenas at random (online play: the guest's pick when the time is
// up); false when the arena screen is not up.
bool ArenaCursorToRandom();

} // namespace swrots::game
