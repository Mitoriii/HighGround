#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace swrots::game {

// The game's own menus, extended by the port: texts of its own, and whether the menus or a level are up.
// How the game's menus work is in docs/research/two-players.md (the pause menu).

// At every boot, after the image is loaded.
void InstallMenus();

// Whether the front end (the shell: title, main menu, Versus and mission select...) is up.
bool InShell();
// Whether this boot is a level's (Versus included): the in-game HUD (IVaderHUD) was set up
// since the image was loaded. The shell stays up in a level (InShell), for the pause menu.
bool InLevel();

// The key the menus give a name (an item's, a screen's, a text id's): the game's string hash (0x222BA0).
uint32_t MenuKey(const char* name);

// A text for a text id the game does not have (an id of the port's own, "IDS_PORT_..."); it can be changed
// at any time and shows from the next frame on.
void SetMenuText(const char* id, const std::wstring& text);
// Such a text as the string table holds one (its length first, then the characters; it stays for the session), or
// null when it was never set.
const wchar_t* MenuTextBuffer(const char* id);
// Texts asked for by one id answered with another's (e.g. the keyboard's wording): `redirect` gets the id's key and
// gives the key to look up (the same for none). Several can be set (each its own ids).
void SetMenuTextRedirect(uint32_t (*redirect)(uint32_t key));

} // namespace swrots::game
