# Controls

## Controllers

Xbox controllers (and anything Windows exposes through XInput) work with the original layout.
PlayStation controllers (DualShock 4, DualSense, DualSense Edge) work directly over USB or
Bluetooth, including rumble: Cross = A, Circle = B, Square = X, Triangle = Y, L1 = White,
R1 = Black, L2/R2 = triggers, Options = Start, Share/Create or a touchpad click = Back.
Controllers can be connected at any time. Up to four players: player 1 is the keyboard plus the
first controller, then Xbox-style controllers, then PlayStation controllers. Other pads (e.g.
Switch) need Steam Input or a similar XInput translator.

## Keyboard and mouse

Bindings live in `controls.ini` next to `swrots.exe`. The file is created with the defaults
below on first run. Each action takes one or more keys, separated by commas. Leave an action
empty to unbind it. The [launcher](launcher.md)'s Controls page changes them without editing the file: press
**Change** next to an action, then the key.

| Action | Xbox button | Default |
|---|---|---|
| MoveForward / MoveBack / MoveLeft / MoveRight | Left stick | W / S / A / D |
| ForceTargetUp / Down / Left / Right | Right stick | I / K / J / L, and mouse movement (below) |
| Jump | A | Space |
| FastAttack | X | Mouse1 (left button) |
| StrongAttack | Y | Mouse2 (right button) |
| CriticalAttack (also interacts with objects) | B | E, Mouse3 |
| Block (block / strafe) | Left trigger | Shift |
| PushGrasp | Right trigger | F |
| SaberThrow | White | Q |
| StunLightning | Black | R |
| ForceHeal | Left + right stick click | H |
| Pause | Start | Escape |
| Back | Back | Tab |
| MenuUp / MenuDown / MenuLeft / MenuRight | D-pad | Arrow keys |
| MenuAccept | A | Enter |
| MenuBack | B | Backspace |
| LeftStickClick / RightStickClick | Stick clicks | (unbound) |
| Walk (hold with the movement keys) | (a partial left-stick push, `WalkSpeed=0.5`) | LCtrl |
| Chat (online play, see below) | (none) | Y |

**Mouse movement is the right stick** while the game has the mouse: to deflect blaster bolts,
hold Block (Shift) and move the mouse in circles, as you would circle the right stick. Moving
the mouse also picks Force targets. In `controls.ini`:

```ini
[Mouse]
RightStick=1      ; 0 turns it off
Sensitivity=1.0   ; higher: less mouse movement for a full stick push
```

A key can also run a command of the console, e.g. `/bind F6 say Well played!`: see
[the console](debug-menu.md#console). Those are kept in `controls.ini` too, under `[Binds]`. There, an accented letter
or one of another alphabet is written as its code (`\u00E9` for `é`); typed as it is in a text editor, an accented letter is
read too.

Key names: `A`-`Z`, `0`-`9`, `F1`-`F24`, `Numpad0`-`Numpad9`, `Space`, `Enter`, `Escape`, `Tab`,
`Backspace`, `Shift`, `Ctrl`, `Alt` (and `LShift`, `RShift`, `LCtrl`, `RCtrl`, `LAlt`, `RAlt`),
`Up`, `Down`, `Left`, `Right`, `Insert`, `Delete`, `Home`, `End`, `PageUp`, `PageDown`,
`CapsLock`, `Mouse1`-`Mouse5`, and `Comma`, `Period`, `Minus`, `Plus`, `Semicolon`, `Slash`,
`Tilde`, `LBracket`, `RBracket`, `Backslash`, `Quote`.

Keyboard input only counts while the game window has focus. Mouse buttons count once you have
clicked into the game (which hides and captures the cursor); that click itself, and clicks on the
title bar or window buttons, are not game input. Alt alone does not release the mouse (Alt+F4 still
quits).

To quit without the keyboard, the main menu has **Quit Game** under Features, and so does the screen after the
title (under New Game and Load Game). Both ask first, in the game's own Yes/No popup.

To skip one of the story's movies, press Start, A or Enter. The first time a mission's movie plays, the game asks first:
left or right to choose, A or Enter to confirm, B to go on watching. Online, it does not ask: the
game's own rule stays, the same for both players.

## Online chat

With the other player there (in the room, on the select screens, in a duel or a mission), **Y** opens a line in the top
left corner. Type the message, then **Enter** sends it and **Escape** gives it up. A message has 120 characters at most.
The game goes on meanwhile: the keyboard and the mouse are the line's, a controller still plays.

Messages show there as `name: message` for 8 seconds, with the menus' "back" sound, and stay in the console (Shift + ²) and in the log. In a mission
they are under the objectives. `/cg_draw2D 0` does not hide them. `/say <message>` in the console sends one too.

`Chat=` in `controls.ini`, or the launcher's Controls page, changes the key (a keyboard key, not a mouse button).

## Picking a Force target

The right stick does not lock the camera on an enemy: it picks who your Force powers go to. Push it, during a fight,
towards an enemy as you see them on the screen. The enemy best placed that way gets a **blue glow**, and your
Force powers go to them. Keep pushing, or push another way, to change; the choice lasts about 5 seconds after you let go,
or until the enemy dies, goes too far away or leaves the screen. Nothing is picked during a cutscene.

## Button prompts

The buttons the game shows (menu footers, tips, the HUD's prompts, the pause screen's combat chart) follow the
device you used last: after a key or the mouse they show the keys bound above, as key caps in the game's own
style and font (mouse buttons as a mouse with that button lit, the arrow keys as arrows); after a controller
button or stick, the controller's own: the game's Xbox buttons with an Xbox controller, and with a PlayStation
controller (DualShock 4, DualSense) its buttons: Cross, Circle, Square and Triangle, L1, R1, L2, R2, L3, R3, Options
and Share (the d-pad and the sticks keep the game's pictures). The PlayStation buttons are the PlayStation 2
game's own pictures, except Options and Share, which it has none of. Tips that tell you to "pull" a trigger say "press" with the keyboard and with a
PlayStation controller (the game's own PlayStation 2 wording). `[Controls] ButtonPrompts` in settings.ini (`Auto`,
`Keyboard`, `Controller`, `PlayStation`, `Xbox`) fixes one look: `PlayStation` is for a PlayStation controller that
Windows sees as an Xbox one (Steam Input, DS4Windows), which cannot be told apart. The caps are made from your bindings when first shown (kept in `cache\prompts`).

**Settings > Controller**, in the main menu and in the pause menu, follows the same rule: with a PlayStation
controller it shows the game's PlayStation 2 controller and labels, which the Xbox disc has but never shows
(`src/game/controllerscreen.cpp`); with the keyboard and mouse it lists the keys bound in `controls.ini` (the first
one of each action) and what they do in the chosen configuration.

How it works (`src/game/prompts.cpp`): every button icon is a 32x32 picture of the game's (the menus'
`s_buttons_xbox_*` and d-pad pictures, the tips' `xboxtipbutton-NN`) loaded and drawn through its texture
interface (vtable 0x561A30: load 0x1F650, release 0x1F5E0, draw 0x1F040) or taken from its handle by the menus'
picture draw (0x2049F0); the port knows which handle is which icon from its file name and draws the key's cap in
its place, and puts the caps into the tips' icon table (0x7F0608, whose sizes the tips' layout reads).
