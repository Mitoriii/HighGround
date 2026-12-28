#pragma once
// The online chat: a line typed over the game (the Chat key, Y: controls.ini), sent with Enter to the other player
// (net/session.h carries it), and the messages, shown for a while in the top left corner (onlinehud.cpp draws them)
// and kept in the console. The game goes on while a line is typed; the keyboard and the mouse are the line's then.

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace swrots::debug {

constexpr int kChatMax = 120;          // characters in a message
constexpr ULONGLONG kChatShownMs = 8000; // how long one stays on screen, its fade (the last second) in it
constexpr ULONGLONG kChatFadeMs = 1000;

struct ChatLine {
    std::string name, text; // UTF-8
    bool playerOne = false; // the host's
    ULONGLONG at = 0;       // GetTickCount64 when it came
};

// Window thread: the game window's messages, before the console's. True: the chat took it.
bool ChatWindowMessage(UINT msg, WPARAM wParam, LPARAM lParam);
// Whether a line is being typed (any thread).
bool ChatOpen();
// When a key was last typed in it (GetTickCount64; 0 never): the player is not away.
ULONGLONG ChatTypedAt();
// A message to the other player (/say, any thread). False when there is nobody to send it to, or it is empty.
bool ChatSay(const std::string& text);

// Game thread, once a frame: sends what was typed, takes what came.
void ChatFrame();
// Game thread: the messages still on screen, the oldest first; the line being typed (false: none).
std::vector<ChatLine> ChatLines();
bool ChatEntry(std::string& text);

} // namespace swrots::debug
