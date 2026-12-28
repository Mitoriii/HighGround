# Settings

Player settings live in `settings.ini` next to `swrots.exe`. The file is created
with defaults on first run. Unknown or out-of-range values are corrected when the game starts.
The game reads it at startup. The [launcher](launcher.md)'s Settings page shows every setting below and writes
the same file; editing it by hand works too.

```ini
[Display]
Width=1280          ; window size (client area, in screen pixels; at least 640x360)
Height=720
Fullscreen=0        ; 1: borderless window covering the primary monitor
VSync=0             ; 1: also wait for the display's refresh when presenting
Stretch=0           ; 1: fill the window (no black bars, the picture may look squashed or stretched)

[Graphics]
ResolutionScale=0   ; internal resolution = 640x480 x this (1-8); 0 = auto (fits the window/screen)
Widescreen=1        ; 1: 16:9 (the game renders anamorphic widescreen); 0: 4:3 with side bars;
                    ; 2: true widescreen at any shape (16:9, 21:9, 32:9...), see below (experimental)
AspectRatio=Auto    ; Widescreen=2: the picture's shape (21:9, 32:9, 3440x1440, 2.39...); Auto: the screen's
                    ; in fullscreen, else the window's (Width x Height)
HudAnchor=1         ; Widescreen=2: 1: HUD pieces near the sides go to the screen's edges; 0: the whole HUD in the middle
HudAspect=Auto      ; Widescreen=2: the HUD keeps within this shape in the middle (e.g. 16:9 on a 32:9 screen);
                    ; Auto: the whole width
Anisotropy=16       ; texture filtering quality, 1 (off) to 16
Bloom=1             ; the game's full-screen bloom; 0 turns it off

[Audio]
Surround=1          ; 1: surround sound when Windows is set to 5.1 or 7.1 (see below); 0: always stereo

[Game]
FpsLimit=30         ; 30 like the original; 60 is experimental
Language=Auto       ; the language the game is told the console uses: Auto (French with the French disc, German
                    ; with the German one, English otherwise), English, French, German, Italian,
                    ; Spanish. Choose one your disc has (the European disc: English, Spanish, Italian)

[Controls]
ButtonPrompts=Auto  ; the buttons shown on screen: Auto (the keyboard's keys or the controller's buttons, whichever
                    ; was used last; a PlayStation controller shows its own buttons), Keyboard, Controller,
                    ; PlayStation, Xbox
```

Notes:

- `ResolutionScale` affects every 3D and 2D element, including the HUD and menus.
  Higher values need more video memory; if the game reports it cannot create the frame
  buffer, lower the value.
- The frame is scaled to fit the window at the chosen aspect ratio, with black bars where the
  window's shape differs (e.g. a maximized window, whose height excludes the title bar and taskbar).
  Resizing the window by its edges keeps the game's aspect ratio, so a resized window has no bars.
  `Stretch=1` fills any window instead.
- `ResolutionScale`: 1 is the original Xbox resolution; auto picks 2 for 720p, 3 for 1080p and 1440p,
  5 for 4K.
- `Widescreen=2` (experimental) is a true widescreen: no stretching at any shape. The game draws its
  usual 4:3 picture, which stays in the middle exactly as on a 4:3 screen, and the 3D scene continues at
  the sides (more is seen to the left and right, nothing is cut at the top or bottom). The HUD keeps its
  shape: pieces that start near a side (the health and Force bars, player 2's) move to that edge of the
  screen, or of the `HudAspect` area; pieces in the middle stay there. Whole-screen effects (bloom, fades,
  the cutscenes' letterbox bars) and the menus' bands of colour reach across the whole width, the menus'
  contents stay 4:3 in the middle, and the front end's background movie covers the whole width (cut at
  the top and bottom); loading screens and story movies stay 4:3 in the middle. The game's own view is widened to match, so what it would leave out beside its 4:3 view (objects,
  parts of the level) is drawn at the sides. Known limits:
  - HUD pieces that touch move together (a label with its band, the portrait with its bars); a group that
    reaches across most of the width stays in the middle. Menus (the front end, the pause menu) are not
    pulled apart. HUD pieces the game draws through its own vertex programs stay in the middle.
    `HudAnchor=0` keeps the whole HUD in the middle, as on a 4:3 screen.
  - A tester's report helps: F11 writes one frame's draws to the log, each screen-space draw with where it
    was placed (`widescreen: x ... at the left edge`).
- `DrawFps` (`[Display]`): 1 shows the frames per second in the top right corner, 0 (the default) hides them; also
  `/cg_drawFPS` in the console.
- `DrawTimer` (`[Display]`): 1 shows the mission's time in the same corner, 0 (the default) hides it; also
  `/cg_drawTimer` in the console.
- `Bloom`: many levels add a blurred copy of the scene (about 35%) for a soft glow around bright
  areas, as on the Xbox. Set it to 0 for a sharper, flatter image. Lightsaber glows are part of the
  blades and are unaffected.
- `Surround`: the game was mixed for 5.1 (Dolby Digital on the Xbox). When the Windows sound device has rear
  speakers (quadraphonic, 5.1 or 7.1 in the Windows speaker setup), each sound goes to the speaker the game
  sends it to: the movies' dialogue to the centre, their low effects to the subwoofer, their rear channels
  to the rear speakers, and the sounds of the 3D world (lightsabers, blasters, voices) are placed around the
  camera, and sent to the centre and the subwoofer too. The subwoofer gets only the low part of what it is
  sent, below 120 Hz. On a 7.1 system the rear channels are shared by the side and back speakers. With a
  stereo device (two speakers, most headphones) nothing changes, whatever the setting. A headset or a
  spatial sound mode (Windows Sonic, Dolby Atmos for Headphones) that Windows sees as 7.1 gets the surround
  mix; `Surround=0` goes back to stereo. `swrots.log` says which is used (`Audio: XAudio2 ready`).

## Online play

`[Online]`:

- `Name`: the name the other players see, also set in the game (Online, Online Settings). Letters without accents,
  digits and spaces, 10 characters at most: a longer one is cut. Empty: the name of the profile you play with.
- `DrawPing`: 1 shows the ping during online play, 0 (the default) hides it; also `/cg_drawPing` in the console.
- `Lagometer`: 1 shows a graph of the connection during online play, 0 (the default) hides it; also `/cg_lagometer`.

## Folders next to the game

| Folder | Contents |
|---|---|
| `saves\` | Save games. This is the Xbox save drive (E:); the game's saves are under `UDATA\4c410017\` |
| `cache\` | Temporary files (the Xbox utility drive, Z:). Safe to delete when the game is not running |
| `mods\` | Mod files (see [modding](modding/README.md)) |
| `GameData\` | The game files extracted from your disc (required) |

- `FpsLimit` overrides `fpsLimit` in the game's `vars_xbox.cfg`. The game was made for 30 fps; 60 is
  experimental: some of the game's logic is timed for 30 and can glitch for a frame at 60. Proper 60 fps
  support is planned.

## Developer options

An optional `[Debug]` section in `settings.ini`:

| Key | Effect |
|---|---|
| `DebugDisplays=1` | Lets the engine draw its debug displays: the fps counter (`fps=true` in `mods\vars_xbox.cfg`), the frame profiler and the memory display. The console's `/debugdisplays` and `/cg_drawDebug` do it while playing |
| `AutoRestart=0` | Character changes (the Characters menu, `/playermodel`) wait for the next level start instead of restarting the running mission |
| `OptionalMoves=0` | Levels load only the moves their own characters use, as on the Xbox (the default). `OptionalMoves=1`, or turning the console's cheats on, makes every level load its characters' optional moves (the duel moves among them: blocks against a lightsaber, the clashes that lead to a saber lock, some specials), so a character played or spawned where the level does not expect it has its whole move set. About 2 MiB more memory |
| `FlightRecorder=1` | Keeps the last 3 seconds of frames; Ctrl+Shift+F10 saves them to `flight\` |
| `TraceSdk=1` | Logs the game's calls into Xbox libraries (verbose) |
| `LogResources=1` | Logs every resource the game loads, with the path a mod file must use |
| `TraceOpen=<text>` | Logs the game functions that open any file whose path contains `<text>` |
