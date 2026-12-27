# Changelog

What changed in each release of HighGround, newest first. Downloads are on the
[releases page](https://github.com/Mitoriii/HighGround/releases).

## [Unreleased]

### The launcher

- **In five languages.** The launcher now speaks English, French, Italian, German and Spanish. It starts in
  the language of Windows when it has it (English otherwise), and the menu at the foot of the sidebar changes
  the language at any time; the choice is kept in `settings.ini` (`[Launcher] Language=`).
- **An Online page.** It lists the public rooms. **Join** starts the game and takes you into the room by itself,
  **Copy code** puts the room's code on the clipboard, and a field joins a room by its code.
  `swrots.exe --join=<room code>` does it from a shortcut.

### Mods

- **A folder per mod.** The launcher now installs each mod into its own folder, `mods\<id>\`, instead of
  mixing its files into `mods\`. A mod can be turned off without removing it, two mods that change the same
  file can both be installed (the higher one in the Installed list wins; **Move up** / **Move down**), and a
  folder with a `mod.json` that you put into `mods\` yourself is a mod too. Loose files in `mods\` work as
  before and win over every mod.
- **Mod details and categories.** A mod shows its size in MB, the date it was published and the date of its
  last update. New categories: Weapons, Music and Interface.

### Console and cheats

- **A console as in Jedi Outcast.** **Shift + ²** (the key left of 1) brings the console down over the top of
  the picture in any game, without a setting. Commands start with a slash, and all but a few need the cheats
  turned on first with `/helpusobi 1`. While a command is typed, the console suggests the commands it can become,
  with their arguments.
- **Jedi Outcast's commands.** `/god`, `/give health|force|all`, `/kill`, `/setforceall`, `/setsaberoffense`,
  `/sabercolor`, `/npc spawn`, `/npc kill all`, `/playermodel`, `/timescale`, `/devmap`, `/map_restart`,
  `/cvarlist`. The port's earlier names still work.
- The developer menu (`[Debug] DebugMenu=1`) keeps its Characters and Game tabs; its Console tab became the
  console.

### Controllers

- **PlayStation button prompts.** With a PlayStation controller (DualShock 4, DualSense) the menus, tips and HUD
  show its buttons (Cross, Circle, Square, Triangle, L1, R1, L2, R2...) instead of the Xbox ones. An Xbox controller
  keeps the game's own, the keyboard its keys. `ButtonPrompts` in settings.ini (and the launcher's Settings) can
  fix `PlayStation` or `Xbox`.

### Online play (in progress)

- An **Online** entry in the main menu, between Multi Player and Settings: Host Game, Join Game (with the host's
  room code), Public Rooms and Online Settings. Versus and the game's own Cooperative missions for two, over the
  Internet or a local network, without an account. The design and where the work stands are in
  `docs/research/netplay.md`.
- Host Game sets the room up first (name, public or private, mode, arena, rounds, time limit, rematch, each explained),
  then Create Room opens it; the settings are kept for the next time. Public Rooms is a table (room, host, mode,
  players), the open rooms first, with a Refresh button and a scroll past eight rooms.
- Online play's screens, popups and notices are in French, Italian and Spanish too, with the game's language
  (`[Game] Language`, or the disc's); in English otherwise.
- Online, the players' names and a duel's clock are drawn by the game itself, in the pause menu's font and white.
- Online, the Restart and Quit vote's texts are the game's own too, as the menus' descriptions; a copied room code shows
  "Copied" in its place for two seconds.
- Online, two PCs of the same home find each other with a VPN on, and the messages of a failed connection are
  plainer.
- Online, a player's name has 10 characters at most; a longer one is cut.
- Online, Yoda's full body shows on the fighters' select screen (it was a striped rectangle).
- `/cg_drawPing 1` shows the ping during online play (now hidden by default), and `/cg_lagometer 1` a graph of how good
  the connection is. Both are kept in `settings.ini`.
- **Online chat.** **Y** opens a line, Enter sends it, Escape gives it up; `/say` in the console does it too. Messages show
  in the top left corner for 8 seconds, with the menus' "back" sound, and stay in the console. The key is `Chat` in `controls.ini` and the launcher.
- `/connect <room code>` joins a room from the console, and `/disconnect` leaves it.
- `/cg_drawFPS 1` shows the frames per second alone, as the ping, and is kept in `settings.ini`. What it showed before,
  the engine's debug displays, is `/cg_drawDebug 1`.
- Closing the game's window during an online game no longer ends in a Windows error report.
- No cheats online: a session's start turns them off, and `/helpusobi 1` answers "Cheats cannot be activated."
- Online, a player on the North American disc and one on a PAL disc (France or Europe) can play together, each with their
  own language. Both need the same version of HighGround.
- Online, the guest sees every Force lightning of the host's, and scenery breaks there as on the host's game.
- Public Rooms need a lobby server: its address goes in `settings.ini` (`Lobby=` under `[Online]`), and the
  server itself is in `lobby/`. Without one, a room is joined with its code.

## [0.1.0] - 2026-12-23

The first release of HighGround: *Star Wars: Episode III - Revenge of the Sith* (original Xbox) running
natively on Windows, from your own copy of the game. The North American and PAL (France, Europe) releases are
supported. Everything is described in the [documentation](https://github.com/Mitoriii/HighGround/blob/main/docs/README.md).

### The launcher

- `swrots.exe` opens a [launcher](https://github.com/Mitoriii/HighGround/blob/main/docs/launcher.md), usable with the mouse, the keyboard or a controller.
  `swrots.exe --play` starts the game directly.
- **Install** from your disc image, with a lightsaber for a progress bar and the list of files copied.
  **Uninstall** asks what to remove besides the game files (cache, shortcuts, saves, settings, mods, logs).
- **Settings**: everything in `settings.ini`. **Controls**: the keyboard and mouse bindings of `controls.ini`
  (press **Change**, then the key), and the controller's layout.
- **Mods**: the mods approved in the [HighGround-mods](https://github.com/Mitoriii/HighGround-mods)
  repository, installed (after a SHA-256 check) or removed in one click, and mods from a `.zip` of your own.
  Programs and scripts are refused.
- The version, and a **Check for update** button that compares it with the latest release.
- In English for now; its language menu lists French, Italian, German and Spanish, greyed out until they are
  translated.

### The game

- Any window size or fullscreen, a higher internal resolution, anisotropic filtering, and a sharp picture on
  high-DPI displays. Widescreen: the game's own 16:9, or true widescreen at any shape (experimental).
- Keyboard and mouse with rebindable keys, Xbox and PlayStation controllers (DualShock 4, DualSense) with
  rumble, and button prompts that follow what you use.
- Level changes and mission restarts in the same window, saving, the game's movies and menus.
- **Quit Game** in the game's menus (the main menu and the screen after the title), in the game's language.
- **Yoda** as a Versus fighter, with **Sith Yoda** as player 2 in Yoda against Yoda.
- A [debug menu](https://github.com/Mitoriii/HighGround/blob/main/docs/debug-menu.md) with the game's own console: play as or spawn any character in story
  levels, your own saber colour, a free camera, a developer map, and the developers' unlock cheat.

### Modding

- [Loose-file mods](https://github.com/Mitoriii/HighGround/blob/main/docs/modding/README.md) in `mods\`: textures, models, music and other game files, without
  rebuilding archives.
- [Custom characters](https://github.com/Mitoriii/HighGround/blob/main/docs/modding/custom-characters.md) and [custom maps](https://github.com/Mitoriii/HighGround/blob/main/docs/modding/custom-maps.md) for
  Versus.

### Known limits

- The game has not been played through from start to finish yet, and 60 fps is experimental. See the
  [known issues](https://github.com/Mitoriii/HighGround/blob/main/README.md#known-issues).
