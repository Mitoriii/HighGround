#pragma once

namespace swrots::debug {

// The Characters menu: who the player is (class, costume, texture set, mesh) and the characters to spawn, picked with
// the picked character standing in the level as a preview. It is a screen of the game's own pause menu
// (game/charscreen.h), reached from its Characters row (there while the cheats are on); B goes back to the pause menu.
// The game stays paused under it: only the preview is updated, and it is drawn above the menu. Player 1's input is the
// menu's.

// Whether the pause menu offers it: the cheats are on and a story character is played.
bool CharactersMenuOffered();
// Opens it without the player (the console's `charmenu`; any thread): the pause menu, then its row. Closing it goes on
// with the game.
void OpenCharactersMenu();
void CloseCharactersMenu();
bool CharactersMenuOpen();

// Game thread, after the frame was presented: its input, its rows and its preview. `listening` is false while the
// console is open (it has the keyboard).
void CharactersMenuFrame(bool listening);

// Whether the characters' AI is off (the console's /notarget). The menu turns it off for itself while it is up: these
// are then what it is outside the menu. SetAiDisabled is false while the game has no options yet. Game thread.
bool AiDisabled();
bool SetAiDisabled(bool disabled);

} // namespace swrots::debug
