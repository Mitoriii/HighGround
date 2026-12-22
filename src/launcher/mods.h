#pragma once
// The mod manager behind the launcher's Mods page: the catalogue of approved mods (a mods.json published in
// the HighGround-mods repository), installing a mod (its files are copied into mods\, which the game reads in
// place of its own files) and removing it again (the files it brought are deleted). No user interface here:
// everything slow runs on one worker thread, and the page reads snapshots.
//
// A mod is a .zip with a mod.json at its root ("id", "name", "version", "author", "description", "category"),
// an optional preview.png / preview.jpg, and its files laid out as under mods\. What the launcher installed
// is recorded in launcher\installed\<id>\ (mod.json, files.txt, the preview).

#include <cstdint>
#include <string>
#include <vector>

namespace swrots::launcher {

struct ModInfo {
    std::string id, name, author, version, description, category, added; // UTF-8; `added` is a date (YYYY-MM-DD)
    // Catalogue entries
    std::wstring download, image; // where the .zip and the picture are: https addresses, or files for a local catalogue
    std::string sha256;           // of the .zip, lowercase hexadecimal
    uint64_t size = 0;            // of the .zip, in bytes
    bool featured = false;
    // Installed mods
    bool approved = false;           // installed from the catalogue (not from a file of the player's)
    std::vector<std::wstring> files; // what it brought, relative to mods\ (backslashes)
};

// A decoded picture (BGRA, top-down) waiting for the page to make a texture of it.
struct ModPicture {
    std::string key; // "catalogue:<id>" or "installed:<id>"
    int width = 0, height = 0;
    std::vector<uint32_t> pixels;
};

struct ModsSnapshot {
    std::vector<ModInfo> catalogue, installed;
    bool catalogueLoaded = false;     // a catalogue is shown (fresh, or the copy saved by an earlier visit)
    std::wstring catalogueNote;       // why it is missing or old; empty when fresh
    int looseFiles = 0;               // files in mods\ that no installed mod brought (the player's own)
    std::wstring message;             // the last operation's outcome
    bool messageIsError = false;
    std::vector<std::wstring> log;    // the last operation's steps
};

// Starts the worker and reads what is installed. `catalogue` is the catalogue's address: https, or a file's path
// (to try a catalogue before publishing it).
void ModsStart(const std::wstring& exeDir, const std::wstring& catalogue);
// Stops what is running and waits for the worker.
void ModsStop();

// Changes each time ModsRead() would return something new.
uint64_t ModsRevision();
ModsSnapshot ModsRead();
// What the worker is doing now (empty when idle), and how far a download is (0-1, or -1 when unknown).
std::wstring ModsActivity();
float ModsProgress();
void ModsCancel();

// Requests; each returns at once.
void ModsRefreshCatalogue();
void ModsInstall(const ModInfo& entry);          // from the catalogue (downloads, checks the SHA-256)
void ModsInstallFile(const std::wstring& zip);   // a .zip of the player's
void ModsRemove(const std::string& id);
void ModsRescan();                               // reads launcher\installed and mods\ again

// Takes one decoded picture, if any is waiting.
bool ModsTakePicture(ModPicture& picture);

// Category names, "All" excluded.
extern const char* const kModCategories[6];

} // namespace swrots::launcher
