#pragma once
// Keyboard and mouse bindings, kept in controls.ini next to the executable.
// Each game action (named as in the game's manual) maps to one or more keys;
// the keys drive the Xbox controller inputs of player 1. Controllers keep
// their normal layout.

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace swrots::input {

// Xbox controller state produced by the keyboard (matches XINPUT_GAMEPAD's
// meaning, with the Xbox's analog buttons).
struct KeyboardPad {
    WORD buttons;            // D-pad, Start, Back, thumb clicks (Xbox bit layout)
    BYTE analog[8];          // A, B, X, Y, Black, White, left trigger, right trigger
    SHORT lx, ly, rx, ry;    // sticks
};

// Loads `path` (creating it with the default layout if missing).
void LoadControls(const std::wstring& path);
// The keys bound to an action (named as in controls.ini, e.g. L"Jump"): virtual keys in their order; none when
// unbound.
std::vector<int> ActionKeys(const wchar_t* action);
// Whether the mouse moves the right stick ([Mouse] RightStick).
bool MouseIsRightStick();

// For the launcher's controls page: the actions in controls.ini's order, and changes to them (each one is
// written to controls.ini at once).
int ActionCount();
const wchar_t* ActionName(int index);
// The controller input an action presses, in words ("Left trigger", "Left stick up"...).
const char* ActionButton(int index);
const std::vector<int>& ActionKeyList(int index);
void SetActionKeys(int index, const std::vector<int>& keys);
// A key's name as controls.ini writes it ("W", "Mouse1", "LCtrl"); empty for a key that cannot be bound.
std::string KeyName(int vk);
// The key of a name, in capitals or not; 0 when there is none.
int KeyFromName(const std::string& name);
struct KeyboardOptions {
    bool mouseRightStick;   // [Mouse] RightStick
    float mouseSensitivity; // [Mouse] Sensitivity, 0.05 - 20
    float walkSpeed;        // [Keyboard] WalkSpeed, 0.1 - 1
};
KeyboardOptions GetKeyboardOptions();
void SetKeyboardOptions(const KeyboardOptions& options);
// Every action and option back to its default.
void ResetControls();

// The on-screen button prompts: true while the player's last input was the keyboard or the mouse (keyboard prompts),
// false while it was a controller. [Controls] ButtonPrompts in settings.ini can hold either;
// SWROTS_PROMPTS=keyboard|controller|playstation|xbox forces one for tests.
bool KeyboardPrompts();
// With a controller's prompts: true while that controller is a PlayStation one (its own symbols are shown), false
// for an Xbox or compatible one (the game's own pictures). ButtonPrompts can hold either too (PlayStation, Xbox): a
// PlayStation controller that Windows sees as an Xbox one (Steam Input, DS4Windows) is not told apart otherwise.
bool PlayStationPrompts();
// Current keyboard/mouse state as controller input; empty when the game
// window is not focused.
KeyboardPad ReadKeyboardPad();
// The keys held now are no game input until they are let go (the chat's Enter, any thread).
void IgnoreHeldKeys();
// Raw mouse motion while the game has the mouse (window thread): read as the right stick.
void AddMouseMotion(LONG dx, LONG dy);
// Mouse wheel turns while the game has the mouse (window thread), in WHEEL_DELTA units.
void AddMouseWheel(SHORT delta);
// Takes the mouse motion and wheel turns since the last call, for the free camera (whose input
// the game does not get).
void TakeMouseInput(LONG& dx, LONG& dy, LONG& wheel);

// The free camera's controls: keyboard and mouse, and player 1's controller.
struct FreeCameraControls {
    float right, forward, up; // movement, each -1 to 1
    float lookX, lookY;       // controller look, -1 to 1 (up is positive)
    LONG mouseDx, mouseDy;    // mouse counts
    float speed;              // hold multiplier: faster above 1, slower below
    int speedSteps;           // base speed changes asked for (wheel, D-pad)
};
// Reads them (nothing while the game window is inactive or the console is open).
FreeCameraControls ReadFreeCameraControls();
// A developer tool's scripted player 1 (on top of the real input): buttons held for that long ("A", "B", "X", "Y",
// "Black", "White", "LT", "RT", "Start", "Back", "Up", "Down", "Left", "Right", several joined with '+'), and the left
// stick held at (x, y) (-1..1) for that long. Any thread.
void ScriptButtons(const char* buttons, double seconds);
// The online tests (net/onlinetrace.h): an online level is being played now (SWROTS_TEST_INPUT="<seconds>:level").
void NoteTestLevel();
void ScriptStick(float x, float y, double seconds);
// Whether player 1's input is held back from the game (the free camera has it).
void HoldPlayerInput(bool hold);
// The same for a menu of the port's own (the Characters menu): the two holds do not undo each other.
void HoldPlayerInputForMenu(bool hold);

// Player 1's input (controller, and keyboard as bound in controls.ini) as a menu of the port's own reads it while the
// game does not get it: the buttons as held now.
struct MenuPad {
    bool up, down, left, right;       // D-pad, or the left stick past half way
    bool a, b, x, y, black, white;    // black and white: RB and LB on today's controllers
    bool leftTrigger, rightTrigger;
    bool start, back;
    float lookX, lookY;               // the right stick, -1 to 1
};
MenuPad ReadMenuPad();

// For SWROTS_TEST_BUTTONS' screen marks (@<screen>): the front end switched screens; `matches` tells whether a mark's
// screen name is the one switched to.
void NoteMenuScreen(bool (*matches)(const char* name, uint32_t key), uint32_t key);

// A controller's state as the game reads it (the Xbox's XINPUT_GAMEPAD): digital buttons (d-pad, Start, Back, the
// sticks' clicks), the 8 analog buttons' pressure (A, B, X, Y, Black, White, the triggers), the sticks.
struct GamePad {
    uint16_t buttons;
    uint8_t analog[8];
    int16_t thumbs[4]; // left x, left y, right x, right y
};
static_assert(sizeof(GamePad) == 18, "GamePad is the Xbox's XINPUT_GAMEPAD");

// What a port's player holds now, as the game would read it without netplay (the keyboard and mouse, controllers,
// the test inputs). Netplay samples it once a frame.
void ReadLivePad(int port, GamePad& pad);
// Netplay (net/rollback.h): the game's reads of ports 0-3 are answered by `source` instead of the PC's devices, as
// long as it returns true: the pad for the frame being played and its packet number (which moves on whenever
// the pad changes). Null for none.
using PadSource = bool (*)(int port, GamePad& pad, uint32_t& packet);
void SetPadSource(PadSource source);
// An online match (net/session.h): ports 0 and 1 connected whatever the PC's devices, from the next start of the game
// (the game looks at its ports when it starts).
void SetOnlinePorts(bool on);

// The game rebooted in-process: its controller ports are closed again.
void ResetPortsForReboot();

} // namespace swrots::input
