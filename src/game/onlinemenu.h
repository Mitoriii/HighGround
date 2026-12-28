#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace swrots::game {

// Online play in the game's own main menu: an Online row between Multi Player and Settings opens the port's screen
// (Host Game, Join Game, the room code, the session's status, Leave); Join Game opens the game's code keyboard to
// type a room code (Ctrl+V pastes one). The session itself is net/session.h. At every boot, after the image is loaded.
void InstallOnlineMenu();

// The room to join by itself once the game is up (`--join <code>`): the title's Start, the player's save when there is
// only one (else the player chooses, or makes, their own), and at the main menu the join, as Join Game does it with
// the same notices. Called once, before the game's first start; its frames from the session's.
// `save`: the saved game to load then (its folder's name; the others are out of the game's sight until the main menu).
void OnlineJoinAtStart(const std::wstring& code, const std::wstring& save = std::wstring());
// What the player is waited for on the way there (its line on the screen, in the game's language), or null.
const char* OnlineJoinHint();
void OnlineJoinAtStartFrame();
// The console's /connect and /disconnect: joins the room with that code as the menu does (from the main menu, gone to
// first; the game's popups say the rest), leaves the room or the match as Leave Room does. Null when done, else why not
// (the console's line).
const char* OnlineConnect(const std::string& code);
const char* OnlineDisconnect();
// Game thread: the sound the menus make on the way back, wherever the game is (its menus, a level). False: it has
// nothing to play it with just then (a loading screen).
bool PlayMenuBackSound();

// The main menu's resource with the Online row (from the main menu's resource patch, quitmenu.cpp).
void PatchMainMenuOnline(std::vector<uint8_t>& data);

// Online play's guest follows the host's front-end screens: whether it follows this one (the room, the Versus
// selects), and the change to it (the Versus select as the Versus row opens it).
bool OnlineFollowsScreen(uint32_t key);
bool OnlineGoToScreen(uint32_t key);
// The room's Start: the Versus fighters' select (tests: the console's online start).
bool OnlineStartVersus();
// The session ended without this player leaving (`why`): the Online screen with the game's popup saying so.
bool OnlineShowLost(const std::string& why);
// The host whose guest left: its room opened again at once and its screen up (the restart after a match brought its
// main menu); a notice there when `notice` (the guest went during a match). False: not yet.
bool OnlineRehost(bool notice, const std::string& why);
// The room code's keyboard is on screen (its legend for pasting: the online HUD).
bool OnlineCodeKeyboardShown();
// The code screen has the game's own Paste prompt (Y; Ctrl+V too).
bool OnlinePastePromptBuilt();
// The room code's keyboard opened (tests: the console's online keyboard).
void OnlineOpenCodeKeyboard();
// In a level: the game's HUD's opacity now (its vitals' fade in and out, as the game last stepped it), 0-1; 1 when it
// cannot be read.
float GameHudAlpha();
// Whether the players play now: a duel's fight itself (not the intros, nor a round's end), or a mission with its HUD (not
// its cutscenes, its game over).
bool GamePlayShown();

} // namespace swrots::game
