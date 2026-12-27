// The online chat (see chat.h).

#include "debug/chat.h"

#include <algorithm>
#include <atomic>
#include <deque>
#include <mutex>

#include "core/log.h"
#include "debug/console.h"
#include "debug/menu.h"
#include "game/lang.h"
#include "game/onlinemenu.h"
#include "input/controls.h"
#include "net/session.h"

namespace swrots::debug {

namespace {

constexpr size_t kLinesKept = 4;            // on screen at once
constexpr size_t kPendingMost = 3;          // typed and not sent yet: no more until they are (no flood)
constexpr ULONGLONG kBetweenMs = 700;       // between two messages sent
constexpr UINT kConsoleScanCode = 0x29;

std::atomic<bool> g_Open{ false };
std::atomic<bool> g_Available{ false };     // there is another player to write to, and no keyboard of the game's up
std::atomic<ULONGLONG> g_TypedAt{ 0 };
bool g_SwallowChar = false;                 // window thread: the character the Chat key types
std::mutex g_Lock;                          // the two below
std::wstring g_Text;
std::deque<std::string> g_Pending;
std::deque<ChatLine> g_Lines;               // game thread

// A character as the game's font can show it (capitals, with the accents of its languages): 0 for none.
wchar_t Shown(wchar_t c)
{
    switch (c) {
    case L'`': case 0xB4: case 0x2018: case 0x2019: return L'\'';
    case 0xAB: case 0xBB: case 0x201C: case 0x201D: return L'"';
    case 0xA0: case 0x202F: return L' ';
    case 0x2013: case 0x2014: return L'-';
    case 0xC5: return L'A';
    case 0xE5: return L'a';
    case 0xD8: return L'O';
    case 0xF8: return L'o';
    case 0xDD: return L'Y';
    case 0xFD: case 0xFF: return L'y';
    case 0xA1: case 0xBF: return c;
    case 0xD0: case 0xD7: case 0xDE: case 0xF0: case 0xF7: case 0xFE: return 0;
    }
    return (c >= 0x20 && c <= 0x7E) || (c >= 0xC0 && c <= 0xFE) ? c : 0;
}

void Add(std::wstring& text, wchar_t c)
{
    const wchar_t* two = c == 0x153 ? L"oe" : c == 0x152 ? L"OE" : c == 0xE6 ? L"ae" : c == 0xC6 ? L"AE" : nullptr;
    const wchar_t one[2] = { two ? L'\0' : Shown(c), 0 };
    for (const wchar_t* p = two ? two : one; *p; ++p)
        if (text.size() < size_t(kChatMax))
            text += *p;
}

// A message as it may be shown, whatever was typed or came: those characters only, kChatMax at most, no spaces
// around it.
std::string Clean(const std::string& utf8)
{
    std::wstring text;
    for (wchar_t c : game::WideText(utf8))
        Add(text, c);
    const size_t first = text.find_first_not_of(L' ');
    if (first == std::wstring::npos)
        return {};
    text = text.substr(first, text.find_last_not_of(L' ') - first + 1);
    std::string out;
    for (wchar_t c : text) { // (below 0x100, all of them)
        if (c < 0x80) {
            out += char(c);
        } else {
            out += char(0xC0 | c >> 6);
            out += char(0x80 | (c & 0x3F));
        }
    }
    return out;
}

std::string Utf8(const std::wstring& text)
{
    std::string out(size_t(WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr)), '\0');
    if (!out.empty())
        WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), out.data(), int(out.size()), nullptr, nullptr);
    return out;
}

// The line is over (sent, given up): the keys still down for it (Enter, Escape) are not the game's.
void Close()
{
    g_Open = false;
    input::IgnoreHeldKeys();
    std::lock_guard<std::mutex> lock(g_Lock);
    g_Text.clear();
}

void Show(const std::string& name, const std::string& text, bool playerOne)
{
    g_Lines.push_back({ name, text, playerOne, GetTickCount64() });
    while (g_Lines.size() > kLinesKept)
        g_Lines.pop_front();
    AddConsoleLine(LineKind::Output, (name + ": " + text).c_str());
    // The menus' sound with it (the player's own messages too), as the game plays it.
    const bool heard = game::PlayMenuBackSound();
    LOG_INFO("Chat: %s: %s%s", name.c_str(), text.c_str(), heard ? "" : " (no sound: the menus are not up)");
}

} // namespace

bool ChatOpen() { return g_Open; }
ULONGLONG ChatTypedAt() { return g_TypedAt; }

bool ChatWindowMessage(UINT msg, WPARAM wParam, LPARAM lParam)
{
    const bool repeat = (lParam & (1 << 30)) != 0;
    if (!g_Open) {
        if (msg == WM_CHAR && g_SwallowChar) { // (the line closed at once)
            g_SwallowChar = false;
            return true;
        }
        if (msg != WM_KEYDOWN)
            return false;
        g_SwallowChar = false;
        if (repeat || !g_Available || MenuOpen() || GetKeyState(VK_CONTROL) < 0)
            return false;
        const std::vector<int> keys = input::ActionKeys(L"Chat");
        if (std::find(keys.begin(), keys.end(), int(wParam)) == keys.end())
            return false;
        g_SwallowChar = true; // TranslateMessage already queued the key's character
        g_TypedAt = GetTickCount64();
        g_Open = true;
        return true;
    }
    if (MenuOpen())
        return false;
    switch (msg) {
    case WM_KEYDOWN:
        g_SwallowChar = false;
        g_TypedAt = GetTickCount64();
        if (((lParam >> 16) & 0xFF) == kConsoleScanCode && GetKeyState(VK_SHIFT) < 0) { // the console instead
            Close();
            return false;
        }
        if (wParam == VK_ESCAPE) {
            Close();
        } else if (wParam == VK_RETURN && !repeat) {
            std::string text;
            {
                std::lock_guard<std::mutex> lock(g_Lock);
                text = Clean(Utf8(g_Text));
                if (!text.empty() && g_Pending.size() >= kPendingMost)
                    return true; // too fast: the line stays
                if (!text.empty())
                    g_Pending.push_back(text);
            }
            Close();
        } else if (wParam == VK_BACK) {
            std::lock_guard<std::mutex> lock(g_Lock);
            if (!g_Text.empty())
                g_Text.pop_back();
        }
        return true;
    case WM_CHAR:
        if (g_SwallowChar) {
            g_SwallowChar = false;
        } else if (wParam >= 0x20 && wParam < 0xFFFF) {
            std::lock_guard<std::mutex> lock(g_Lock);
            Add(g_Text, wchar_t(wParam));
        }
        return true;
    case WM_KEYUP:
    case WM_DEADCHAR:
        return true;
    }
    return false;
}

bool ChatSay(const std::string& text)
{
    const std::string clean = Clean(text);
    if (clean.empty() || !g_Available)
        return false;
    std::lock_guard<std::mutex> lock(g_Lock);
    if (g_Pending.size() >= kPendingMost)
        return false;
    g_Pending.push_back(clean);
    return true;
}

void ChatFrame()
{
    static ULONGLONG sentAt = 0;
    static bool hadSession = false;
    const net::OnlineStatusInfo s = net::OnlineStatus();
    const bool session = s.phase == net::OnlinePhase::Playing;
    if (!session && !hadSession)
        return;
    hadSession = session;
    // (not while the game goes from one place to another: its own picture is covered then)
    g_Available = session && !s.entering && !s.leaving && !game::OnlineCodeKeyboardShown();
    if (g_Open && !g_Available)
        Close();
    if (!session) {
        g_Lines.clear();
        std::lock_guard<std::mutex> lock(g_Lock);
        g_Pending.clear();
        return;
    }
    const ULONGLONG now = GetTickCount64();
    std::string text;
    if (now - sentAt >= kBetweenMs) {
        std::lock_guard<std::mutex> lock(g_Lock);
        if (!g_Pending.empty()) {
            text = g_Pending.front();
            g_Pending.pop_front();
        }
    }
    if (!text.empty() && net::OnlineSendChat(text)) {
        sentAt = now;
        Show(s.localName, text, s.host);
    }
    for (const std::string& came : net::OnlineTakeChat()) {
        const std::string clean = Clean(came);
        if (!clean.empty())
            Show(s.remoteName, clean, !s.host);
    }
}

std::vector<ChatLine> ChatLines()
{
    const ULONGLONG now = GetTickCount64();
    while (!g_Lines.empty() && now - g_Lines.front().at >= kChatShownMs)
        g_Lines.pop_front();
    return { g_Lines.begin(), g_Lines.end() };
}

bool ChatEntry(std::string& text)
{
    if (!g_Open)
        return false;
    std::lock_guard<std::mutex> lock(g_Lock);
    text = Utf8(g_Text);
    return true;
}

} // namespace swrots::debug
