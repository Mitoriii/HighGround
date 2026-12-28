#pragma once

namespace swrots::game {

// The story's movies the game does not let the player skip (the first time a mission's is seen: the opening one with
// no saved game): Start or A (Enter) pauses the movie and asks, with the game's own Yes/No popup and in its
// language, whether to skip it. The movies the game does let the player skip are skipped at once, as they always were.
// At every boot, after the image is loaded.
void InstallSkipMovie();

// Whether the popup is being drawn now: its bands reach across the whole width of a wide screen (d3d/draw.cpp).
bool SkipMovieBands();

} // namespace swrots::game
