# Installing

You need your own copy of *Star Wars: Episode III - Revenge of the Sith* for the original Xbox: the
North American release, or the PAL release (France, *La Revanche des Sith*; Germany, *Die Rache der
Sith*; or Europe, in English, Spanish and Italian). This project contains no game files, only fourteen small
button pictures.

1. Download the [latest release](https://github.com/Mitoriii/HighGround/releases/latest) and unpack it into a
   folder of your choice, e.g. `C:\Games\HighGround`. `swrots.exe` and `core.dll` are all the game needs.
2. Start `swrots.exe`. Its [launcher](launcher.md) opens on the **Install** page. Choose your disc image:
   - an `.iso` (an Xbox disc image: XISO or a full Redump-style image), or
   - a `.7z`, `.zip` or `.rar` archive containing one (unpacked with Windows' built-in `tar`,
     Windows 10 1803 or newer; if that fails, unpack it yourself and choose the `.iso`).

   A disc image you already extracted works too, from the command line: `swrots.exe --install <folder>`, with the
   folder that has `default.xbe`.
3. Tick the shortcuts you want (Start menu, desktop) and press **Install**. The game files are copied into
   `GameData\` next to `swrots.exe` (about 2.5 GB, plus the same again temporarily when unpacking an
   archive), after a check that the image is a supported release (see the [README](../README.md#requirements)).
   The lightsaber fills as the files are copied; the list under it names them.
4. The shortcuts use the game's own icon (`swrots.ico`, taken from the game's executable).

The page then becomes **Play**. From the command line, `swrots.exe --install <image>` opens the launcher
with that image already chosen, and `swrots.exe --play` starts an installed game without the launcher.

## Updating

The version is at the bottom of the launcher's menu. **Check for update** compares it with the latest release
and, when there is a newer one, opens its page. Download it, close the launcher and the game, and replace
`swrots.exe` and `core.dll` with the new ones. The game files, your saves, settings and mods are kept.

## Uninstalling and reinstalling

**Uninstall**, on the launcher's Play page, deletes `GameData\` and asks what else to remove: the cache, the
shortcuts and icon, your saved games (`saves\`), your settings (`settings.ini`, `controls.ini`), your mods
(`mods\`), the logs and screenshots. What you do not tick is kept. Windows no longer opens
[room links](launcher.md#room-links) with it. `swrots.exe` and `core.dll` stay; delete
their folder to remove everything.

To reinstall, uninstall and install again. To switch releases (e.g. from the North American disc to the
French one), install from the other disc image; keep the saves of each release apart, in case one release
does not accept the other's.

## RecompLauncher

Releases include a `recomplauncher.json`, so [RecompLauncher](https://recomplauncher.com) can install
the game: pick your disc image, or the folder it was extracted to, on its setup screen, and it installs the game
files, shows the main [settings](settings.md) and the [key bindings](controls.md) on the game's page and backs up
`saves\`. Its setup step is
`swrots.exe --prepare --install=<image or folder>`: the same setup as above, without a window or questions (no
shortcuts are created), writing its progress to standard output and its log to `logs\setup.log`. It
does nothing when `GameData\` is already installed, and exits without starting the game. RecompLauncher
starts the game with `swrots.exe --play`, without HighGround's own launcher. To open that launcher instead, for its
mods and online play, set **Play opens** to **HighGround's launcher** in the game's settings there: RecompLauncher then
adds `--launcher`, which opens it even with `--play`. RecompLauncher also brings the updates, so
HighGround's launcher, when started from it, has no **Check for update** and does not tick the shortcuts.

## Folder layout

| | |
|---|---|
| `swrots.exe`, `core.dll` | The game |
| `GameData\` | Game files from your disc (never modified) |
| `saves\` | Save games |
| `mods\` | Mods ([modding guide](modding/README.md)) |
| `launcher\` | The launcher's records: the mods it installed (`installed\`), its downloads (`cache\`) |
| `cache\` | Temporary files |
| `settings.ini` | [Settings](settings.md) |
| `controls.ini` | [Controls](controls.md) |
| `logs\` | `swrots.log` (this run; include it when reporting a problem), `swrots.previous.log` (the run before, e.g. one that crashed), `Message.log` (the game's own messages), `launcher.log` (the launcher's) |

## Troubleshooting

- **Lightsaber blades away from their hilts** (seen on Intel Iris Xe integrated graphics): Intel's graphics
  driver draws them in the wrong place. On a laptop that also has an NVIDIA or AMD graphics card, let the game
  use it: Windows Settings → System → Display → Graphics → add `swrots.exe` → **High performance**. Otherwise,
  update the Intel graphics driver.
- **On Linux, a Steam Deck or a handheld**: the same download runs through Proton: see
  [Linux, Steam Deck and handhelds](linux.md).
- **Anything else**: [report it](https://github.com/Mitoriii/HighGround/issues/new/choose) with
  `logs\swrots.log`; it records your system, graphics card and frame rate.
