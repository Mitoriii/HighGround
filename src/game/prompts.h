#pragma once

#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace swrots::game {

// The on-screen button prompts for the keyboard and mouse (docs/controls.md): while the player's last input was the
// keyboard or the mouse (input::KeyboardPrompts), every Xbox button the game shows (menu footers, tips, the HUD's
// prompts, the pause screen's moves) is drawn as the key bound to it in controls.ini instead: key caps in the game's
// two icon looks, labelled with the game's own font, made at run time. With a PlayStation controller
// (input::PlayStationPrompts), that controller's buttons instead (Cross, Circle, Square, Triangle, L1...), the
// PlayStation 2 game's own pictures. With an Xbox controller, the game's own again.
// At every boot; `cache`: where the made pictures are kept.
void InstallPrompts(const std::wstring& cache);

// A button's picture in the menus' look, made the first time: a key cap labelled `label` (`keyboard`) or a controller's
// small round button (START, BACK) named so, or OPTIONS and SHARE with a PlayStation controller. Its texture's width,
// and its drawn part's columns in it (32 high).
bool ButtonPicture(bool keyboard, const char* label, void*& picture, int& width, int& left, int& right);

// Draws the cap of the key bound to an action (as named in controls.ini), or one cap for the four of a direction (up,
// left, down, right; the mouse for Force targeting when it moves the right stick), `height` high, the key's right edge at
// `right`, in the menus' units; as a menu draws. False when no key is bound.
bool DrawKeyCap(std::initializer_list<const wchar_t*> actions, float right, float top, float height, float alpha);

// Draws a picture (characters.h, LoadPictureFile) in the menus' units, as a menu draws.
void DrawMenuPicture(void* handle, float x, float y, float w, float h, float alpha);

// A picture (an STX file, `w` x `h`, called `name`) made from one of the game's own at `scale`, that one's top left
// corner at (left, top); false when the game has no such picture.
bool MakeScaledPicture(const std::string& lowerSource, const std::string& name, int w, int h, float scale, float left,
    float top, std::vector<uint8_t>& stx);

} // namespace swrots::game
