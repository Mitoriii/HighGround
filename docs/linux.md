# Linux and handheld compatibility

HighGround is a Windows program: the game's own code is 32-bit Windows-style machine code running inside it,
on Direct3D 9. On Linux it runs through Proton (Steam's compatibility layer) or Wine. There are two ways:

- [the AppImage](#the-appimage): one file from the release, which sets Proton up by itself;
- [through Steam](#through-steam), as a non-Steam game with the release's `.zip` (a community guide, tested on
  several devices).

## The AppImage

> New, and not yet tested on as many systems as the Steam way. If it does not start, please
> [report it](#reporting-a-problem), and use Steam meanwhile.

You need your own copy of the game as an `.iso` ([installing](install.md)), a 64-bit x86 Linux, and `python3`
(every common distribution has it).

1. Download `HighGround-<version>-x86_64.AppImage` from the
   [latest release](https://github.com/Mitoriii/HighGround/releases/latest).
2. Make it executable: in your file manager, **Properties → Permissions → Allow executing as a program**, or
   `chmod +x HighGround-*.AppImage`.
3. Start it. **The first start takes a few minutes**, with nothing on screen for part of it: Proton and the
   Steam runtime are downloaded (about a gigabyte, into `~/.local/share/umu`) and the game's Windows folder is
   created. Starting it from a terminal shows what is happening.
4. The [launcher](launcher.md) opens. Choose your `.iso` (your files are under the `Z:` drive, your home folder
   at `Z:\home\<you>`) and press **Install**, then **Play**. Use the `.iso` itself rather than an archive:
   unpacking archives relies on a Windows tool that Proton may not have. The shortcut boxes of the Install page
   do nothing useful here; untick them.

If your system says it cannot mount the AppImage (no FUSE), run it with `--appimage-extract-and-run`.

### Where things are

| | |
|---|---|
| `~/.local/share/HighGround/game/` | `swrots.exe`, `core.dll`, and everything of the [folder layout](install.md#folder-layout): `GameData`, `saves`, `mods`, `settings.ini`, `logs`... |
| `~/.local/share/HighGround/prefix/` | The Wine prefix (the game's "Windows") |
| `~/.local/share/umu/` | Proton and the Steam runtime, shared with other programs that use umu |

| `~/.local/share/applications/highground.desktop` | The entry in your applications menu, once the game is installed |

The AppImage itself can be anywhere, and holds nothing of yours. To remove everything, delete it,
`~/.local/share/HighGround` and the menu entry.

### The icon and the menu entry

The AppImage file shows HighGround's own icon, two crossed lightsabers. The game's icon is part of the game,
so it is not in the AppImage: as on Windows, HighGround makes it from your own copy when the game is installed
(`swrots.ico`, next to `swrots.exe`). From then on, the game's window has it, and your applications menu gets a
**HighGround** entry with it, which starts the AppImage from where it is. Moved the AppImage? Start it once
from its new place and the entry follows.

### Options

Arguments go to the program: `./HighGround-*.AppImage --play` starts the game without the launcher, and
`--install ~/games/disc.iso` opens the launcher with that image chosen (a Linux path is fine).

What runs the program is the first of these that is there: the command in `HIGHGROUND_RUNNER`; the
[umu-launcher](https://github.com/Open-Wine-Components/umu-launcher) of your system (`umu-run`); the one
inside the AppImage; `wine`. Environment variables choose otherwise:

| | |
|---|---|
| `PROTONPATH=GE-Proton` | Use the latest Proton GE instead of UMU-Proton (or the path of a Proton you have) |
| `HIGHGROUND_RUNNER=wine` | Use your system's Wine (it must run 32-bit programs), or any command: it is given `swrots.exe` and the arguments |
| `HIGHGROUND_HOME=<folder>` | Another folder than `~/.local/share/HighGround` |
| `WINEPREFIX=<folder>` | Another Wine prefix |
| `HIGHGROUND_MENU=0` | Do not add HighGround to the applications menu |

### Updating

Download the new AppImage and start it: it replaces `swrots.exe` and `core.dll` in
`~/.local/share/HighGround/game/`. The game files, saves, settings and mods stay. The launcher's
**Check for update** tells when there is one.

### How the AppImage is made

`packaging/linux/build-appimage.sh <folder with swrots.exe and core.dll> <version>` builds it on Linux from a
Windows build: the two files, `AppRun` (the script that copies them to your folder and starts them),
and umu-launcher's `umu-run`. No Linux build of HighGround itself exists: it would be a different program, as
the game's code needs a 32-bit x86 Windows process around it. `sh packaging/linux/test-apprun.sh` checks
`AppRun` without Wine.

## Through Steam

These steps were performed, reviewed, and submitted by community member chatgipity. Hardware tested includes
a ROG Ally X handheld, a Lenovo Yoga Slim 7i laptop, and an AMD Ryzen 7 5700X3D desktop. Each device was
running Bazzite 44, a Fedora-based Linux OS, and tested with Proton Experimental. Another user reported playing on a Steam Deck LCD (SteamOS) using Proton GE 10-24.

You need your own copy of the game as an `.iso` ([installing](install.md)). Use the `.iso` itself rather
than an archive: unpacking archives relies on a Windows tool that Proton may not have.

### Setting up

1. **Add it to Steam.** Download and extract the release `.zip`, right-click `swrots.exe` and choose
   **Add to Steam** (if on a Steam Deck, this will be from Desktop Mode).
2. **Choose Proton.** In Steam, right-click the new `swrots.exe` entry: **Properties → Compatibility →
   Force the use of a specific Steam Play compatibility tool**, and pick **Proton Experimental** (or
   Proton GE).
3. **Create its Proton folder.** Launch it once. When the launcher's window opens, close it. Steam has now
   made the game's own Windows folder (its *prefix*).
4. **Find the prefix.** A non-Steam game gets a number of its own (its app ID). The Protontricks app lists
   it next to `swrots.exe`; the prefix is then:

   ```
   /home/<you>/.steam/steam/steamapps/compatdata/<app ID>/pfx/dosdevices/c:/
   ```

5. **Move the game into it.** There, create `Games/SWROTS/`, and copy `swrots.exe`, `core.dll` and your
   `.iso` into it.
6. **Point Steam at it.** In the entry's **Properties**, set:
   - **Target**: the full path of that `swrots.exe`, in quotation marks:
     `"/home/<you>/.steam/steam/steamapps/compatdata/<app ID>/pfx/dosdevices/c:/Games/SWROTS/swrots.exe"`
   - **Start In**: the folder it is in, without quotation marks:
     `/home/<you>/.steam/steam/steamapps/compatdata/<app ID>/pfx/dosdevices/c:/Games/SWROTS/`
7. **Install.** Launch it. In the [launcher](launcher.md), choose your `.iso` and press **Install**, then
   **Play**. The launcher works with the controller.

Settings and controls are on the launcher's Settings and Controls pages, and in the `.ini` files in that folder
([settings](settings.md), [controls](controls.md)). To skip the launcher, add `--play` to the entry's
**Launch Options**.

### Updating

Extract the new release and replace `swrots.exe` and `core.dll` in `c:/Games/SWROTS/` inside the prefix.
The game files, saves, settings and mods stay.

## Reporting a problem

Include `logs/swrots.log` from the game's folder (with the AppImage, `~/.local/share/HighGround/game/logs/`).
It records the Proton (Wine) version, the GPU, the sound output and the frame rate, so please say which way
you used and which Proton too. If the AppImage does not get as far as the launcher, start it from a terminal
with `UMU_LOG=debug` and include what it prints.
