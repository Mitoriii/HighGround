#pragma once
// The console's keys and files, as Jedi Outcast's: a key that runs commands (/bind), files of commands (/exec,
// autoexec.cfg) and the console's text saved to a file (/condump).

#include <windows.h>

#include <string>
#include <utility>
#include <vector>

namespace swrots::debug {

// The commands a key runs, kept in controls.ini ([Binds]); none removes the key's.
void SetBind(int vk, const std::string& commands);
std::string BindOf(int vk);
std::vector<std::pair<int, std::string>> AllBinds();
// Whether a key can be bound: not Shift, Ctrl or Alt, nor a mouse button.
bool CanBind(int vk);
// The game window's messages, once the chat and the console have had them (window thread): a bound key's press queues
// its commands. The game still gets the key.
void BindWindowMessage(UINT msg, WPARAM wParam, LPARAM lParam);

// A line's commands, separated by ";", each with its "/" (one is added when missing). /say and /bind take the rest of
// the line, ";" included.
std::vector<std::string> SplitCommands(const std::string& line);

// The commands of <name>.cfg, next to the executable: one line each, "//" starting a comment. False when it cannot be
// read or the name is not a plain file name.
bool ReadCommandFile(const std::string& name, std::vector<std::string>& commands);
// Writes the text to logs\<name>.txt; its path from the game's folder, or empty when it could not.
std::string WriteConsoleFile(const std::string& name, const std::string& text);

} // namespace swrots::debug
