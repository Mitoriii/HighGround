// Skipping a story movie the game would play to its end (see skipmovie.h).
//
// A movie plays on a thread of its own (0x2390A0): until it ends, it asks the callback at 0x787794 whether to go on and
// has the player decode and show a frame (0x238F90, which draws the movie's last picture again when there is no new
// one, calls the function at 0x7E7F74 to draw over it (the subtitles, 0x215BE0) and presents). The callback answering 0
// ends the movie as a skip does (black twice, 0x7E7F65 set).
//
// The callback of the story's movies and the logos is 0x16860. It goes on without reading the controllers while the
// launch settings (game.h, kLaunchSettingsHolder) have none of
//   - +0x27 allowskipmovie (Default_Xbox.cfg, 0 on the disc);
//   - +0x28 allowgameskipmovie (the saved game has already been past the mission, 0x2DFB10);
//   - +0x30 clear: set as a movie starts (0x16320) when it was not yet played since the console was started
//     (alreadyPlayedMovieList);
// otherwise A or Start ends the movie. The port puts itself between the thread and both functions, by the addresses the
// two instructions read them from, and asks when the game would not have let the player skip.
//
// The question is the game's own Yes/No popup (YesNoPopup, vtable 0x5D9E08; quitmenu.cpp has how the menus open theirs):
// the port makes one of its own (0x2EA3E0), starts it (slot 0: its pictures and its texts) and runs it over the movie's
// picture, without a screen or an owner:
//   - +0x08 its item (one of the port's, without children: the popup only counts them here), +0x18 focused, +0x19 shown;
//   - +0x84 opening, +0x85 closing, +0x78 the time since, +0x80 how far it is open; +0xB0 the highlighted answer
//     (1 Yes), +0xAC the time since it changed;
//   - +0xB8 1: it closes by itself when player 1's controller is not the one at +0xA8 any more, which only a menu's opening
//     sets (0x2E7000): 0 here; +0xA4 who is told that it closed, set there too: null here;
//   - slot 2 (a frame's time) moves it, slot 3 draws it, slot 23 closes it. Its events (slot 4) are left alone, for
//     their sounds need the menus: the port reads the buttons and sets the answer.
// Its drawing asks the shell (0x7F637C) for the menus' colours and to draw pictures (vtable 0x5DAE50, slots 0x2F4 and
// 0x308, neither of which uses the shell itself). There is not always a shell while a movie plays, so the instructions
// of the popup's drawing that read it are given an object of the port's with that vtable instead.
//
// While the popup is up the movie is paused (the player's slot 0x28, mwPlyPause) and so are the subtitles: they take no
// time as passed when the time of their last frame (0x78CDDC) is 0.
//
// Online the question is not asked: it would stop one player's game and not the other's. A netplay match's start leaves
// all of this out (the popup allocates and loads through the game, which must run the same on both PCs), and it does not
// open while there is a session. The game's own rule stays.

#include "game/skipmovie.h"

#include <windows.h>

#include <atomic>

#include "core/log.h"
#include "core/patch.h"
#include "game/game.h"
#include "game/menus.h"
#include "game/release.h"
#include "input/controls.h"
#include "kernel/sched.h"
#include "net/session.h"

namespace swrots::game {

namespace {

static GAME_VA(kReadKeepPlaying, 0x002390A3); // mov eax, [0x787794]
constexpr uint8_t kReadKeepPlayingBytes[] = { 0xA1, 0x94, 0x77, 0x78, 0x00 };
static GAME_VA(kReadDrawOver, 0x00238E0D); // mov eax, [0x7E7F74]
constexpr uint8_t kReadDrawOverBytes[] = { 0xA1, 0x74, 0x7F, 0x7E, 0x00 };
static GAME_VA(kKeepPlaying, 0x00787794);
static GAME_VA(kDrawOver, 0x007E7F74);
static GAME_VA(kStoryKeepPlaying, 0x00016860);
constexpr const char* kTitleText = "IDS_PORT_SKIP_MOVIE_TITLE";
constexpr const char* kMessageText = "IDS_PORT_SKIP_MOVIE_MESSAGE";
constexpr uint32_t kAllowSkip = 0x27, kAllowGameSkip = 0x28, kFirstPlay = 0x30; // launch settings

static GAME_VA(kMovie, 0x007E7F24);     // -> the movie, or null; +4 its player (mwPly)
static GAME_VA(kMovieLock, 0x007E7DF0); // a critical section, entered and left through the kernel's imports
static GAME_VA(kEnterLock, 0x0055F664);
static GAME_VA(kLeaveLock, 0x0055F660);
constexpr uint32_t kPlayerPauseSlot = 0x28; // cdecl (player, bool)

static GAME_VA(kSubtitleLastFrame, 0x0078CDDC);
static GAME_VA(kSubtitleFont, 0x0078CDCC);
constexpr uint32_t kDrawingInHolder = 0x18; // the engine's 2D drawing
constexpr uint32_t kSetFontSlot = 0x20;     // thiscall (font)

static GAME_VA(kMakePopup, 0x002EA3E0);       // cdecl () -> a YesNoPopup
static GAME_VA(kPopupSetTitle, 0x002E8B80);   // thiscall (text, its length first)
static GAME_VA(kPopupSetMessage, 0x002E99E0); // the same
constexpr uint32_t kStartSlot = 0x00, kFrameSlot = 0x08, kDrawSlot = 0x0C, kCloseSlot = 0x5C;
constexpr uint32_t kItem = 0x08, kFocused = 0x18, kShown = 0x19, kTime = 0x78, kOpenness = 0x80, kOpening = 0x84,
                   kClosing = 0x85, kOwner = 0xA4, kAnswerTime = 0xAC, kAnswer = 0xB0,
                   kWatchesController = 0xB8;
constexpr uint32_t kPictures[] = { 0x9C, 0xA0, 0xBC, 0xC0, 0xC4, 0xC8 }; // the pictures' handles
static GAME_VA(kClear, 0x005049C0); // D3DDevice_Clear, stdcall (rectangles, them, what, colour, depth, stencil)
constexpr uint32_t kClearDepth = 1;
static GAME_VA(kFonts, 0x0068DA64);
static GAME_VA(kFindFont, 0x000A63F0); // thiscall (number) -> the font, or null
constexpr int kTextFont = 1, kTitleFont = 3;

static GAME_VA(kShell, 0x007F637C);
static GAME_VA(kShellVtable, 0x005DAE50);
constexpr uint32_t kShellFlags = 0x0C, kShellReady = 0x40000;
// Where the popup's drawing reads the shell: the instructions' address operands.
uint32_t kShellReads[] = { 0x002E6D78, 0x002E6E2A, 0x002E7BEA, 0x002E7C5C, 0x002E7E58, 0x002E93D8, 0x002E946F,
    0x002E95A8, 0x002E9814, 0x002E984B, 0x002E98C5 };
GAME_VAS(kShellReads);

using KeepPlayingFn = bool(__cdecl*)();
using DrawOverFn = bool(__cdecl*)(uint32_t);

template <typename T> T& At(uint32_t address) { return *reinterpret_cast<T*>(uintptr_t(address)); }

template <typename Fn> Fn Slot(uint8_t* object, uint32_t offset)
{
    return reinterpret_cast<Fn>(uintptr_t(At<uint32_t>(At<uint32_t>(uint32_t(uintptr_t(object))) + offset)));
}

// All of it is the movie's thread's (one movie at a time).
bool g_Open = false;
bool g_Resuming = false;  // the first frame after the question: the subtitles still have its time to leave out
input::MenuPad g_Held;    // the last frame's buttons
DWORD g_Thread = 0;       // the movie's thread
ULONGLONG g_LastFrame = 0;
std::atomic<bool> g_Bands{ false };

uint8_t* g_Popup = nullptr; // this boot's
bool g_PopupTried = false, g_PopupReady = false;
ULONGLONG g_PopupFrame = 0;
alignas(4) uint8_t g_Item[0x100];
uint8_t g_ShellStandIn[0x40];
const void* g_ShellPointer = g_ShellStandIn;

struct Texts {
    const wchar_t* title;
    const wchar_t* message;
};

Texts LocalTexts()
{
    switch (ConsoleLanguage()) {
    case 3: return { L"Film \u00FCberspringen", L"M\u00F6chtest du den Film \u00FCberspringen?" };
    case 4: return { L"Passer la cin\u00E9matique", L"Voulez-vous passer la cin\u00E9matique ?" };
    case 5: return { L"Saltar la escena", L"\u00BFQuieres saltar la escena?" };
    case 6: return { L"Salta il filmato", L"Vuoi saltare il filmato?" };
    default: return { L"Skip Cutscene", L"Do you want to skip the cutscene?" };
    }
}

bool HasFont(int number)
{
    uint8_t* fonts = At<uint8_t*>(kFonts);
    return fonts &&
        reinterpret_cast<void*(__fastcall*)(uint8_t*, void*, int)>(uintptr_t(kFindFont))(fonts, nullptr, number);
}

bool MakePopup()
{
    g_Popup = reinterpret_cast<uint8_t*(__cdecl*)()>(uintptr_t(kMakePopup))();
    if (!g_Popup)
        return false;
    *reinterpret_cast<uint8_t**>(g_Popup + kItem) = g_Item;
    // (what the memory held until then)
    *reinterpret_cast<uint8_t**>(g_Popup + kOwner) = nullptr;
    Slot<void(__fastcall*)(uint8_t*, void*)>(g_Popup, kStartSlot)(g_Popup, nullptr);
    for (uint32_t picture : kPictures)
        if (!*reinterpret_cast<void**>(g_Popup + picture)) {
            LOG_WARN("Skip movie: the popup's picture at +0x%X did not load", picture);
            return false;
        }
    const Texts texts = LocalTexts();
    SetMenuText(kTitleText, texts.title);
    SetMenuText(kMessageText, texts.message);
    return true;
}

// Opens the popup, making it the first time. False when the game cannot show it.
bool OpenPopup()
{
    if (!g_PopupTried) {
        if (!HasFont(kTextFont) || !HasFont(kTitleFont)) {
            LOG_WARN("Skip movie: the menus' fonts are not loaded (%d %d)", HasFont(kTextFont), HasFont(kTitleFont));
            return false;
        }
        g_PopupTried = true;
        g_PopupReady = MakePopup();
        LOG_INFO("Skip movie: the popup is %s (shell %p)", g_PopupReady ? "ready" : "not available", At<void*>(kShell));
    }
    if (!g_PopupReady)
        return false;
    using SetTextFn = void(__fastcall*)(uint8_t*, void*, const wchar_t*);
    reinterpret_cast<SetTextFn>(uintptr_t(kPopupSetTitle))(g_Popup, nullptr, MenuTextBuffer(kTitleText));
    reinterpret_cast<SetTextFn>(uintptr_t(kPopupSetMessage))(g_Popup, nullptr, MenuTextBuffer(kMessageText));
    *reinterpret_cast<float*>(g_Popup + kTime) = 0.0f;
    *reinterpret_cast<float*>(g_Popup + kOpenness) = 0.0f;
    *reinterpret_cast<float*>(g_Popup + kAnswerTime) = 0.0f;
    g_Popup[kOpening] = 1;
    g_Popup[kClosing] = 0;
    g_Popup[kShown] = 0;
    g_Popup[kFocused] = 1;
    g_Popup[kAnswer] = 0; // No first, as the game's popups open
    g_Popup[kWatchesController] = 0;
    g_PopupFrame = GetTickCount64();
    return true;
}

void Highlight(bool yes)
{
    if ((g_Popup[kAnswer] != 0) == yes)
        return;
    g_Popup[kAnswer] = yes;
    *reinterpret_cast<float*>(g_Popup + kAnswerTime) = 0.0f;
}

// The popup, a frame of it (its closing too).
void DrawPopup()
{
    const ULONGLONG now = GetTickCount64();
    const float seconds = float(now - g_PopupFrame) / 1000.0f;
    g_PopupFrame = now;
    Slot<char(__fastcall*)(uint8_t*, void*, float)>(g_Popup, kFrameSlot)(g_Popup, nullptr, seconds);
    if (!g_Popup[kOpening] && !g_Popup[kClosing] && !g_Popup[kShown])
        return;
    // its pictures are depth-tested, and a movie leaves the last level's or menu's depths in the frame
    reinterpret_cast<void(__stdcall*)(uint32_t, const void*, uint32_t, uint32_t, float, uint32_t)>(uintptr_t(kClear))(
        0, nullptr, kClearDepth, 0, 1.0f, 0);
    g_Bands = true;
    Slot<void(__fastcall*)(uint8_t*, void*, float)>(g_Popup, kDrawSlot)(g_Popup, nullptr, seconds);
    g_Bands = false;
    // the menus' texts leave no font set: the subtitles' again
    if (uint8_t* drawing = *reinterpret_cast<uint8_t**>(At<uint8_t*>(kLaunchSettingsHolder) + kDrawingInHolder))
        Slot<void(__fastcall*)(uint8_t*, void*, uint32_t)>(drawing, kSetFontSlot)(drawing, nullptr,
            At<uint32_t>(kSubtitleFont));
}

// The game itself plays this movie to its end.
bool Refused()
{
    const uint8_t* holder = At<uint8_t*>(kLaunchSettingsHolder);
    const uint8_t* settings = holder ? *reinterpret_cast<uint8_t* const*>(holder + 4) : nullptr;
    return settings && !settings[kAllowSkip] && !settings[kAllowGameSkip] && settings[kFirstPlay];
}

void PauseMovie(bool pause)
{
    using LockFn = void(__stdcall*)(void*);
    void* lock = reinterpret_cast<void*>(uintptr_t(kMovieLock));
    At<LockFn>(kEnterLock)(lock);
    if (uint8_t* movie = At<uint8_t*>(kMovie))
        if (uint8_t* player = *reinterpret_cast<uint8_t**>(movie + 4))
            Slot<void(__cdecl*)(uint8_t*, int)>(player, kPlayerPauseSlot)(player, pause);
    At<LockFn>(kLeaveLock)(lock);
}

void Close()
{
    g_Open = false;
    g_Resuming = true;
    PauseMovie(false);
    Slot<void(__fastcall*)(uint8_t*, void*)>(g_Popup, kCloseSlot)(g_Popup, nullptr);
}

// The question, a frame of it. False to end the movie.
bool Ask()
{
    const ULONGLONG now = GetTickCount64();
    const input::MenuPad pad = input::ReadMenuPad();
    if (g_Thread != GetCurrentThreadId() || now - g_LastFrame > 1000) { // another movie
        g_Thread = GetCurrentThreadId();
        g_Open = g_Resuming = false;
        g_Held = pad; // a button still held from the menus does not count
    }
    g_LastFrame = now;
    const input::MenuPad held = g_Held;
    g_Held = pad;
    const bool a = pad.a && !held.a, b = pad.b && !held.b, start = pad.start && !held.start;
    if (!g_Open) {
        if ((a || start) && !net::OnlineSession() && OpenPopup()) {
            g_Open = true;
            PauseMovie(true);
            LOG_INFO("Skip movie: asked whether to skip it");
        }
        return true;
    }
    if (!g_Popup[kShown])
        return true; // still opening
    if (pad.left && !held.left)
        Highlight(true);
    if (pad.right && !held.right)
        Highlight(false);
    if (a && g_Popup[kAnswer]) {
        LOG_INFO("Skip movie: skipped");
        Close();
        return false;
    }
    if (a || b || start) {
        LOG_INFO("Skip movie: going on");
        Close();
    }
    return true;
}

bool __cdecl KeepPlayingHook()
{
    const uint32_t callback = At<uint32_t>(kKeepPlaying);
    if (!callback)
        return true;
    if (!reinterpret_cast<KeepPlayingFn>(uintptr_t(callback))())
        return false;
    return callback != kStoryKeepPlaying || !Refused() || Ask();
}

bool __cdecl DrawOverHook(uint32_t frameTime)
{
    if (g_Open || g_Resuming)
        At<uint32_t>(kSubtitleLastFrame) = 0;
    g_Resuming = false;
    bool result = true;
    if (const uint32_t drawOver = At<uint32_t>(kDrawOver))
        result = reinterpret_cast<DrawOverFn>(uintptr_t(drawOver))(frameTime);
    if (g_PopupReady && g_Thread == GetCurrentThreadId())
        DrawPopup();
    return result;
}

// What the two instructions read instead of the game's variables.
const void* g_KeepPlayingHook = reinterpret_cast<const void*>(&KeepPlayingHook);
const void* g_DrawOverHook = reinterpret_cast<const void*>(&DrawOverHook);

} // namespace

bool SkipMovieBands() { return g_Bands; }

void InstallSkipMovie()
{
    g_Open = g_Resuming = false;
    g_Bands = false;
    g_Thread = 0;
    g_Popup = nullptr; // the last boot's is gone with its memory
    g_PopupTried = g_PopupReady = false;
    if (kernel::SchedActive()) // a netplay match's start
        return;
    if (!MatchesCode(kReadKeepPlaying, kReadKeepPlayingBytes, sizeof kReadKeepPlayingBytes) ||
        !MatchesCode(kReadDrawOver, kReadDrawOverBytes, sizeof kReadDrawOverBytes)) {
        LOG_WARN("Skip movie: the movie player's code is not as expected; first-time movies cannot be skipped");
        return;
    }
    for (uint32_t read : kShellReads)
        if (At<uint32_t>(read) != kShell) {
            LOG_WARN("Skip movie: the popup's code is not as expected; first-time movies cannot be skipped");
            return;
        }
    *reinterpret_cast<uint32_t*>(g_ShellStandIn) = kShellVtable;
    *reinterpret_cast<uint32_t*>(g_ShellStandIn + kShellFlags) = kShellReady;
    const uint32_t shell = uint32_t(reinterpret_cast<uintptr_t>(&g_ShellPointer));
    for (uint32_t read : kShellReads)
        PatchBytes(read, &shell, 4);
    const uint32_t keepPlaying = uint32_t(reinterpret_cast<uintptr_t>(&g_KeepPlayingHook));
    const uint32_t drawOver = uint32_t(reinterpret_cast<uintptr_t>(&g_DrawOverHook));
    PatchBytes(kReadKeepPlaying + 1, &keepPlaying, 4);
    PatchBytes(kReadDrawOver + 1, &drawOver, 4);
}

} // namespace swrots::game
