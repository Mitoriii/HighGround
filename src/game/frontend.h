#pragma once

namespace swrots::game {

// The port's hooks on the front end's own screens: the Versus character select (its scrolling
// strip of heads, roster.h) and Select Arena (the custom maps, custommaps.h, and the duel's launch on the one chosen).
// At every boot, after the image is loaded.
void InstallFrontEnd();

} // namespace swrots::game
