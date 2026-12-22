# The launcher

`swrots.exe` opens a launcher before the game: **Play** (or **Install**), **Settings**, **Controls** and
**Mods**. It works with the mouse, the keyboard (arrows, Enter, Esc) or a controller (D-pad or left stick, A, B). It is in
English for now; its language menu already lists French, Italian, German and Spanish, greyed out until they
are translated. (The game's own language is a [setting](settings.md).)

To start the game without the launcher, run `swrots.exe --play`: for a shortcut of your own, Steam, or another
launcher. Without the game files there is nothing to play, so the launcher opens anyway.

## Play / Install

- **Install** copies the game files from your disc image into `GameData\`: choose the image, tick the
  shortcuts you want, press **Install**. The progress bar is a lightsaber whose blade grows as the files
  are copied, with the list of files under it. **Cancel** stops and leaves nothing behind. Details and
  accepted files: [installing](install.md).
- **Play** starts the game.
- **Uninstall** deletes the game files and asks what else to remove: the cache, the shortcuts and icon, your
  saved games, your settings and key bindings, your mods, the logs and screenshots. Saved games, settings and
  mods are kept unless you tick them. `swrots.exe` and `core.dll` stay, so you can install again; delete their
  folder to remove everything.

## Settings

Everything in [`settings.ini`](settings.md) (window, picture, graphics, frame rate, the game's language, button
prompts), and the debug menu's switch. Every change is written at once and applies the next time the game
starts.

## Controls

Two tabs; changes are written at once, as on the Settings page.

- **Keyboard / mouse**: the bindings of [`controls.ini`](controls.md). **Change** replaces an action's keys
  with the next key or mouse button you press, **Add** gives it one more, **Clear** unbinds it. Also the mouse
  as the right stick, its sensitivity, and the walk speed.
- **Controller**: the controller's layout, for reference. It is the game's own and is not changed here.

`settings.ini` and `controls.ini` can still be edited by hand.

## Version and updates

The version is at the foot of the menu. **Check for update** asks GitHub for the project's latest release and
compares; when there is a newer one, the button opens its page. Nothing is checked or downloaded unless you
press it.

## Mods

- **Browse** lists the mods approved in the [HighGround-mods](https://github.com/Mitoriii/HighGround-mods)
  repository, with their picture, author, version, size and description. **Install** downloads the mod,
  checks that it is exactly the file that was approved (its SHA-256), and copies its files into `mods\`.
  **Update** appears when the list has a newer version.
- **Installed** lists what the launcher installed, each with **Remove**, which deletes exactly the files the
  mod brought. **Install a mod from a file** installs a `.zip` of your own or from someone you trust (it is
  not checked by anyone). Files you put into `mods\` yourself are counted and left alone.
- **Make or share a mod** explains the format below and links to the repository.

The launcher only goes online on this page, and only to GitHub: for the list, the pictures and the mods you
install.

### What a mod is

A `.zip` with, at its top (or inside one folder):

| | |
|---|---|
| `mod.json` | `{ "id": "my-mod", "name": "My mod", "version": "1.0", "author": "You", "category": "Characters", "description": "What it changes." }` |
| `preview.jpg` or `preview.png` | A 16:9 picture (optional) |
| everything else | The mod's files, laid out as under `mods\` (see [getting started](modding/getting-started.md)) |

- `id`: 2 to 48 lowercase letters, digits, `-` or `_`; it names the mod for good (a new version keeps it).
- `category`: `Gameplay`, `Characters`, `Maps`, `Skins`, `Audio` or `Other`.
- A mod is game data. The launcher refuses a `.zip` that contains programs or scripts (`.exe`, `.dll`,
  `.bat`, `.cmd`, `.ps1`, `.vbs`, `.js`, `.msi`, `.lnk`, `.reg` and the like) or links.
- Two mods that change the same file cannot be installed together, and a mod never replaces a file you put
  into `mods\` yourself: the launcher says which file is in the way.

What the launcher installed is recorded in `launcher\installed\<id>\` (the mod's `mod.json`, its picture, and
`files.txt`, the list of its files). Deleting a mod's files by hand is harmless; **Remove** then clears its
record.

### Another catalogue

To try a catalogue before publishing it, name it in `settings.ini`:

```ini
[Launcher]
ModCatalogue=D:\HighGround-mods\mods.json   ; a mods.json on this PC, or an https address on GitHub
```

Entries of a catalogue on this PC may point to `.zip` files next to it, and need no SHA-256. The catalogue's
format is described in the HighGround-mods repository.

## How it is made

`src/launcher/`: a window drawn with Dear ImGui on its own Direct3D 9 device (`launcher.cpp`), one file per
page (`page_play.cpp`, `page_settings.cpp`, `page_mods.cpp`), the mod manager without any interface
(`mods.cpp`), HTTPS downloads through WinHTTP and SHA-256 (`net.cpp`) and a small JSON reader (`json.cpp`).
Installing and uninstalling the game are `src/core/install.cpp`. When **Play** is pressed, the launcher starts
`swrots.exe --play` and exits, so the game runs in a process of its own. The launcher writes
`logs\launcher.log`; the game's own logs are not touched by it.
