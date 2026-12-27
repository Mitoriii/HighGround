#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace swrots::debug {

// Bridge to the engine's own console (console.cpp in the game): commands typed
// in the debug menu run through the game's command handling (`set`, `listvars`,
// `help` and the game's commands), and the text the console prints -- which the
// Xbox build discards -- is collected for display.

enum class LineKind : uint8_t { Output, Error, Engine, Port };

struct ConsoleLine {
    LineKind kind;
    std::string text;
};

// Routes the console's print methods to the collected log. Call at every boot, after the image is
// loaded.
void InstallConsoleHooks();

// Adds a line to the log (any thread).
void AddConsoleLine(LineKind kind, const char* text);

// A game variable's value as the engine formats it ("true", "0.5", "100"), or false when there is no
// console yet or no such variable (or it cannot be read now). Game thread (the menu's frame).
bool ReadGameVariable(const char* name, std::string& value);
// Sets a game variable, as `set` does. Game thread.
bool WriteGameVariable(const char* name, const std::string& value);

// Queues a command line (any thread); it runs on the game thread at the next frame. This is the debug
// menu's way in: the line is a command as it is, without the console's "/" and whatever the cheats' state.
void QueueConsoleCommand(const std::string& line);
// Queues a line typed in the console (any thread): a command starts with "/", and all but a few need the
// cheats turned on first (/helpusobi 1).
void QueueTypedCommand(const std::string& line);
// Whether /helpusobi 1 was typed since the game started; never during an online session (its start turns them off).
bool CheatsEnabled();
// What can be typed after the "/", sorted by name: for the console's Tab key and its suggestions.
struct TypedCommandInfo {
    std::string name;
    std::string usage; // "<class> [<costume>]   what it does"; empty for an earlier name kept for habit
    bool free;         // works without the cheats
};
const std::vector<TypedCommandInfo>& TypedCommands();

// Game thread, between frames: runs the queued commands.
void RunQueuedConsoleCommands();

// A copy of the log lines from index `first` on; returns the total count so far.
size_t CopyConsoleLines(size_t first, std::vector<ConsoleLine>& out);
void ClearConsole();
// True once after the log was cleared (the `clear` command).
bool ConsoleCleared();

} // namespace swrots::debug
