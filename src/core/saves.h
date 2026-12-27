#pragma once

#include <windows.h>

#include <string>
#include <vector>

namespace swrots {

// One of the player's saved games: a folder of <saves>\UDATA\4c410017 with the game's file "jedi" in it.
struct SavedGame {
    std::wstring folder;  // the folder's name (12 hexadecimal digits)
    std::wstring name;    // as the player typed it (the file: a u32 version, then 10 wide characters at most)
    FILETIME written = {}; // when it was last saved
};

// The saved games under a save drive's folder, the last written first.
std::vector<SavedGame> ListSavedGames(const std::wstring& savesFolder);
// Whether it can be a saved game's folder name (what --save takes).
bool SavedGameFolderName(const std::wstring& name);

} // namespace swrots
