#pragma once
// Links to an online room, `highground://join/<code>` (a web page's or Discord's Join button): Windows starts
// `swrots.exe --link "<link>"`, and the launcher asks the player before it joins.
// A link comes from the web: nothing of it is used but a room code that has exactly a code's form.

#include <windows.h>

#include <string>

namespace swrots {

// The room code of a link (15 characters), empty when the link is anything else.
std::string LinkRoomCode(const std::wstring& link);

// Makes this swrots.exe the program that opens the links, for this Windows user. Called with the game installed: at
// each start of the launcher (the folder may have moved) and after an installation.
void RegisterJoinLinks();
// Undone, when it is this swrots.exe that opens them (another copy keeps its own).
void RemoveJoinLinks();

// Gives the link's code (empty: not a right link) to the launcher this swrots.exe already has open, and brings it to the
// front. False when there is none, or it is about to close.
bool GiveLinkToLauncher(const std::string& code);
// The same on the launcher's side: whether a WM_COPYDATA is such a link, and its code.
bool ReadGivenLink(const COPYDATASTRUCT* data, std::string& code);

// The mutex a running game holds, one per copy running from the same folder ("" for the first, then "2"... "8").
constexpr int kMostGames = 8;
std::wstring GameMutexName(const std::wstring& exeDir, const std::wstring& copy);
// Whether the game is running from this folder.
bool GameRunning(const std::wstring& exeDir);

} // namespace swrots
