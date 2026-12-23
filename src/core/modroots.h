// The folders mods are read from, in the order they are looked in.
//
// mods\ next to swrots.exe holds loose files (laid out as on the disc: mods\characters\..., mods\maps\...) and one
// folder per mod: a folder of mods\ with a mod.json at its top (mods\<id>\mod.json) is a mod, laid out the same
// way inside (mods\<id>\characters\..., mods\<id>\maps\...). A file is taken from the first of these that has it:
// mods\ itself (a player's own files win), then the mods in load order.
//
// mods\load_order.txt (written by the launcher, or by hand) holds one mod's folder name per line, the first being
// looked in first; a line starting with `-` turns that mod off. Mods it does not name come after, by name.
#pragma once
#include <string>
#include <vector>

namespace modroots {

struct Entry {
    std::wstring id;   // the mod's folder name
    bool enabled;
};

// The file's name inside mods\.
extern const wchar_t* const kLoadOrderFile;

// Every mod folder of `mods` (the folder mods\, no trailing backslash) in load order, those turned off included.
std::vector<Entry> ReadLoadOrder(const std::wstring& mods);
// Writes mods\load_order.txt; false when it could not be written.
bool WriteLoadOrder(const std::wstring& mods, const std::vector<Entry>& order);

// Looks at `mods` now: from here on Roots and Find answer for it. Called at every start of the game.
void Set(const std::wstring& mods);
// The folders in the order they are looked in (no trailing backslash): mods\ itself, then every mod turned on.
std::vector<std::wstring> Roots();
// The folder mods\ itself ("" before Set).
std::wstring Folder();
// The first root that has `rest` ("\characters\x.ini": a backslash first), as a file or a folder: its root in
// `root` and its attributes in `attributes`. False when none has it.
bool Find(const std::wstring& rest, std::wstring& root, unsigned long* attributes = nullptr);
// The first root's file `rest` (not a folder) as a full path, "" when none has it.
std::wstring FindFile(const std::wstring& rest);

} // namespace modroots
