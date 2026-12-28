# The launcher

`swrots.exe` opens a launcher before the game: **Play** (or **Install**), **Online**, **Settings**, **Controls**
and **Mods**. It works with the mouse, the keyboard (arrows, Enter, Esc) or a controller (D-pad or left stick, A, B). It
speaks English, French, Italian, German and Spanish: see [Language](#language).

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

## Online

The public rooms open right now, with their host, mode, players, the host's version of HighGround and room code. The
list is the game's own (Online > Public Rooms: the lobby at `Lobby=` under `[Online]` in `settings.ini`, or the
project's); it refreshes every few seconds while the page is shown.

- **Join** starts the game and takes you into the room: it passes the title, loads your save, and joins from the main
  menu. With several saves the launcher first asks which one to use (each with its name and when it was last saved).
  Without a save, the page says to create one in the game first, and Join is off. A room that is gone or does not
  answer is said in the game. A room that has its two players is grey.
- **Copy code** puts the room's code on the clipboard, to send to a friend.
- **Join with a room code** is for a room that is not public: type or paste the code its host gave you.

A friend sees your room but cannot join it? A VPN on the host's PC can keep players outside its network out: turn it off,
then open the room again (its code is made anew). Both PCs also need the same version of HighGround: a room
whose version is in red has another than yours.

`swrots.exe --join=<room code>` does the same without the launcher (a shortcut, a script). With several saves the game
then stops at their list, for you to choose; `--save=<folder>` chooses one, by its folder's name in
`saves\UDATA\4c410017` (12 letters and digits).

### Room links

A web page or a Discord message can link to a room: `highground://join/<room code>`, the code's 15 characters in capitals,
without the dashes. The link opens the launcher (or the one already open), which shows the code and asks; **Join** then
does the same as on the page. It never joins by itself. If the game is already open, close it first. A link that is
anything else than a room code is refused.

Windows learns to open these links with your `swrots.exe` when its launcher starts with the game installed, or when it
installs the game (for your Windows account only: `HKEY_CURRENT_USER\Software\Classes\highground`). With several copies of
HighGround, the last launcher started opens them. **Uninstall** removes this. If you only ever start the game with
`--play`, or from RecompLauncher, open the launcher once
(RecompLauncher's [**Play opens**](install.md#recomplauncher) setting can do it).

## Settings

Everything in [`settings.ini`](settings.md) (window, picture, graphics, frame rate, the game's language, button
prompts). Every change is written at once and applies the next time the game
starts.

## Controls

Two tabs; changes are written at once, as on the Settings page.

- **Keyboard / mouse**: the bindings of [`controls.ini`](controls.md). **Change** replaces an action's keys
  with the next key or mouse button you press, **Add** gives it one more, **Clear** unbinds it. Also the mouse
  as the right stick, its sensitivity, and the walk speed.
- **Controller**: the controller's layout, for reference. It is the game's own and is not changed here.

`settings.ini` and `controls.ini` can still be edited by hand.

## Language

The launcher starts in the language of Windows when it has it (French, Italian, German, Spanish), and in
English otherwise. The menu at the foot of the sidebar changes it at any time, at once; the choice is kept in
`settings.ini`:

```ini
[Launcher]
Language=French   ; English, French, Italian, German or Spanish; without this line, the language of Windows
```

This is the launcher's language only. The game's own language is a [setting](settings.md) (**Game language**, shown with the
European disc),
and what a mod says about itself is shown as its author wrote it.

## Version and updates

The version is at the foot of the menu. **Check for update** asks GitHub for the project's latest release and
compares; when there is a newer one, the button opens its page. The launcher checks and downloads nothing unless you
press it. Started from [RecompLauncher](install.md#recomplauncher), which installs the updates itself, the launcher
says so instead of showing the button.

Online play needs the latest release. When there is a newer one, the game says so on its **Online** menu, which stays
closed until you update. The game asks GitHub only when the cursor is on **Online**, or when you join a room from the
launcher or a link. Without an answer, online play opens as usual.

## Mods

- **Browse** lists the mods approved in the [HighGround-mods](https://github.com/Mitoriii/HighGround-mods)
  repository, with their picture, author, version, size, the date they were published and the date of their
  last update, and their description. **Install** downloads the mod,
  checks that it is exactly the file that was approved (its SHA-256), and gives it a folder of its own,
  `mods\<id>\`. **Update** appears when the list has a newer version.
- **Installed** lists the mods, each with **Remove** (deletes its folder), **Turn off** / **Turn on** (its
  files stay, the game does not read them) and **Move up** / **Move down**: when two mods have the same file,
  the one higher in the list wins. **Install a mod from a file** installs a `.zip` of your own or from someone
  you trust (it is not checked by anyone). Files you put into `mods\` itself are counted and left alone; they
  win over every mod.
- **Make or share a mod** explains the format below and links to the repository.

The launcher goes online on this page (only to GitHub: for the list, the pictures and the mods you install), on the
[Online](#online) page (only to the lobby) and for **Check for update**.

### What a mod is

A `.zip` with, at its top (or inside one folder):

| | |
|---|---|
| `mod.json` | `{ "id": "my-mod", "name": "My mod", "version": "1.0", "author": "You", "category": "Characters", "description": "What it changes." }` |
| `preview.jpg` or `preview.png` | A 16:9 picture (optional) |
| everything else | The mod's files, laid out as under `mods\` (see [getting started](modding/getting-started.md)) |

- `id`: 2 to 48 lowercase letters, digits, `-` or `_`; it names the mod for good (a new version keeps it).
- `category`: `Gameplay`, `Characters`, `Maps`, `Skins`, `Weapons` (hilts, blasters), `Music`, `Audio` (voices
  and sounds), `Interface` (menus, HUD, fonts) or `Other`.
- A mod is game data. The launcher refuses a `.zip` that contains programs or scripts (`.exe`, `.dll`,
  `.bat`, `.cmd`, `.ps1`, `.vbs`, `.js`, `.msi`, `.lnk`, `.reg` and the like) or links.
- Optional: `"published"` and `"updated"`, dates as `YYYY-MM-DD`, shown for a mod installed from a file (a mod
  installed from the list gets the list's dates).
- `id` may not be the name of one of the game's own folders (`characters`, `maps`, `meshes`, `interfc`...).

### Where mods live

Each mod has its folder, `mods\<id>\`, with its `mod.json`, its picture and its files laid out as under
`mods\` (`mods\<id>\characters\...`, `mods\<id>\maps\...`). Any folder of `mods\` that has a `mod.json` is a
mod: unpacking a mod's `.zip` there by hand works too, and deleting the folder removes it.

A file is taken from the first place that has it: `mods\` itself (your own loose files), then the mods from
the top of the **Installed** list down. That order, and which mods are off, is kept in `mods\load_order.txt`:
one folder name per line, a leading `-` for a mod that is off; mods it does not name come last, by name.
Two mods that change the same file can therefore both be installed: the higher one wins for that file.

A mod installed by HighGround 0.1.0, whose files were copied into `mods\` itself (recorded in
`launcher\installed\<id>\`), is still listed and removed as before; updating it moves it into its folder.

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

### Translations

Every text the launcher shows is written in English in the code and passed through `T()` (`lang.h`); a
language is a list of "English text, its text" pairs in `src/launcher/lang_<code>.cpp`. A text a language does
not have is shown in English, so nothing breaks when a text is added.

- To correct a translation, edit its line in `lang_fr.cpp`, `lang_it.cpp`, `lang_de.cpp` or `lang_es.cpp`.
- To add a text, write it in English inside `T("...")` (or `Tf`, `Tw`, `Label`, or `N_("...")` for an entry of
  a list translated where it is shown), then add it to each language. `{0}`, `{1}`... stand for what the
  launcher fills in, and may change places in a translation.
- To add a language, copy a `lang_*.cpp`, translate it, and add it to `Language`, `kNames`, `kKeys`, the list
  of tables and `SystemLanguage()` in `lang.h` / `lang.cpp`.
- `python tools/check_translations.py` tells what each language is missing, what it no longer needs, and where
  `{0}` differs from the English; `--list` prints every English text.

The port's own texts in the game (online play) work the same way, with their own lists: `src/game/lang.h` and
`src/game/lang_*.cpp`. The same script checks them.
