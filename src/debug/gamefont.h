#pragma once
// The game's own interface typeface for the port's overlays: font_small_white, the menus' and the pause screen's
// (interfc\fonts\ on the disc). For the lines the game cannot draw itself (it is starting again under them).

#include <string>

struct ImDrawList;
struct ImVec2;
struct IDirect3DDevice9;

namespace swrots::debug {

// The height of the font's line in the menus' 640 x 480: a pause menu's row.
constexpr float kGameFontLine = 24.0f;

// Text (UTF-8, shown in capitals: the font has no others) at `at`, its line `height` pixels high, its letters
// `stretch` times as wide as they are drawn on the sheet (the game's 16:9 picture is its 4:3 one stretched).
// False (nothing drawn) and 0 when the font cannot be had yet.
bool GameFontText(ImDrawList* draw, const ImVec2& at, float height, float stretch, unsigned colour,
    const std::string& text);
float GameFontWidth(float height, float stretch, const std::string& text);

// The device's life: the sheet is a texture of the device.
void GameFontDeviceCreated(IDirect3DDevice9* device);
void GameFontDeviceReleasing();

} // namespace swrots::debug
