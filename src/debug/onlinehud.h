#pragma once

namespace swrots::debug {

// Online play's notices over the game's picture (net/session.h): in a match the ping in the top right corner
// (/cg_drawPing 1), the lagometer under it (/cg_lagometer 1) and the chat in the top left one (chat.h); while the match starts, what it waits for; when the two games part (a desync) a warning; when the session
// ends, why, for a few seconds. In the game's own font (gamefont.h). Inside the overlay's ImGui frame, on the game
// thread; drawn by this PC only (nothing of the game's own changes), so the two PCs may show different things.
// The frame rate (/cg_drawFPS 1) and the mission's time (/cg_drawTimer 1) too, above the ping, online or not.
void DrawOnlineHud();
// Whether there is a session or the frame rate or the time to show (the overlay is drawn then).
bool OnlineHudWanted();

} // namespace swrots::debug
