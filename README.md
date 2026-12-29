# HighGround

**An unofficial, native Windows port of *Star Wars: Episode III - Revenge of the Sith* (original Xbox).**

HighGround is not an emulator: the game's own code runs directly on your PC, and the parts of the Xbox it
relied on (its kernel, Direct3D, audio and controllers) are replaced by native Windows code.

<a href="https://recomplauncher.com/game/highground"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

> **You need your own copy of the game.** This project contains no game code, audio or other game data, and no art but fourteen small button pictures.

> **Status: early development.** The game boots, plays its movies and menus, and is playable through level
> changes, restarts and saving. It has not been played through from start to finish yet. Expect bugs;
> [reports](#reporting-problems) are very welcome.

[Quick start](#quick-start) · [Features](#features) · [Controls](#controls) · [Documentation](#documentation) ·
[Known issues](#known-issues) · [Building](#building-from-source) · [Changelog](CHANGELOG.md)

## Quick start

1. Download the [latest release](../../releases/latest) and unpack it into a folder of your choice, e.g.
   `C:\Games\HighGround`.
2. Run `swrots.exe`. Its launcher opens: choose your disc image (an Xbox `.iso` / `.xiso`, or a `.7z` /
   `.zip` / `.rar` containing one) and press **Install**. It checks the release, copies the game files into
   `GameData\` (about 2.5 GB) and adds a Start menu shortcut.
3. Press **Play**. The launcher's **Settings** and **Controls** pages hold the game's settings and key
   bindings, and its **Mods** page installs mods.

More: [installing](docs/install.md) and [the launcher](docs/launcher.md). On Linux or a Steam Deck, the
same download runs through Proton: see [Linux and Steam Deck](docs/linux.md).

## Requirements

- 64-bit Windows 10 (1803) or newer. (The port itself is a 32-bit program, but it needs the address
  space a 64-bit Windows gives 32-bit programs.)
- A Direct3D 9 capable graphics card (anything from the last 15 years).
- Your own disc image of *Star Wars: Episode III - Revenge of the Sith* for the Xbox (the game's executable,
  `default.xbe`, must be one of these):

  | Release | MD5 of `default.xbe` |
  |---|---|
  | North America (USA) | `6460ef37862de3af364a0563a0a18c4e` |
  | France (PAL), *La Revanche des Sith* | `84ae8a86018f3ab4a1b5756b238cefd2` |
  | Germany (PAL), *Die Rache der Sith* | `b1dc4943303fcd521b236dad01e432c1` |
  | Europe (PAL: English, Spanish, Italian) | `a48f65aa84a9848030b8644e1fd35b89` |

## Features

### Online play

- **Versus and the Cooperative missions with a friend**, over the Internet or a local network, without an account:
  **Online** in the main menu, or the launcher's [Online page](docs/launcher.md#online). Join with a room code or from
  the list of public rooms, and chat with the other player. New in 0.4.0: reports are welcome.
- **Players with different discs can play together**, each in their own language.

### Display, sound and controls

- **Any window size or fullscreen**, higher internal resolution, anisotropic filtering, and a sharp picture on
  high-DPI displays.
- **Surround sound** (5.1 or 7.1) when Windows is set to it.
- **Widescreen**: the game's own 16:9, or true widescreen at any shape (21:9, 32:9; experimental).
- **Keyboard and mouse**, Xbox and PlayStation controllers (DualShock 4, DualSense) with rumble. The button
  prompts follow what you use: your keys, the Xbox buttons or the PlayStation ones.
- **No restarts**: level changes and mission restarts happen in the same window, like on the console.
- **Quit Game** in the menus, for a way out of fullscreen without Alt+F4: on the main menu (under Features) and
  on the screen after the title (under New Game and Load Game). It asks first, in the game's own Yes/No popup.

### A new fighter

- **Yoda** in Versus, the game's planned but unfinished fighter: his own select-screen cell, always unlocked.
  In Yoda against Yoda, player 2 is **Sith Yoda**, with a red saber.

### Play your way

- **Any character in story levels**, in any costume or body, changed on the spot from the
  [console](docs/debug-menu.md) (`/playermodel IAnakin duel`) or the pause menu's Characters menu. Like the
  commands below, it needs the cheats on: `/helpusobi 1`.
- **Spawn any character** on your side or against you (`/npc spawn IVader`), and remove them again (`/npc remove`).
- **Your own saber colour** (`/sabercolor red`, or any colour), which power-ups no longer change.
- **Free camera** (`/freecam`), without the game's shake and zoom. With `/set timeScale 0` and `/set hud 0`, a simple
  photo mode.
- **Developer map** (`/devmap`): an empty, lit floor to test anything without a mission in the way.
- **Unlock everything** with the developers' own cheat, `/unlockprofile`.

### Launcher

- **[A launcher](docs/launcher.md)** in front of the game, usable with a mouse, keyboard or controller:
  install from your disc image (with a lightsaber for a progress bar), play, or uninstall and choose what goes.
- **Every setting and key binding** on its Settings and Controls pages, instead of editing `.ini` files.
- **In five languages**: English, French, Italian, German and Spanish, changed at any time.
- **A mod manager**: browse the mods approved in
  [HighGround-mods](https://github.com/Mitoriii/HighGround-mods), install or remove them in one click, or
  install a mod from a `.zip` of your own. Each mod has its own folder, and can be turned off or moved up and down
  the list when two change the same file.
- **The version you have**, and a **Check for update** button that compares it with the latest release.

### Achievements

- **[Recomp Achievements](docs/achievements.md)**, when the game is started from RecompLauncher: the story and bonus
  missions, full skill trees, everything there is to unlock, duels and a secret one.

### Modding

- **[Loose-file mods](docs/modding/README.md)**: replace textures, models and other game files without rebuilding
  archives.
- **[Custom characters](docs/modding/custom-characters.md)** with their own select-screen slot, model, voice,
  sabers, Force powers and intro (`mods\characters`).
- **[Custom maps](docs/modding/custom-maps.md)** for Versus and the developer map (`mods\maps`).
- **[Console](docs/debug-menu.md)** (Shift + ², `/helpusobi 1` for the cheats), with the game's own hidden
  variables and debug displays, and a Characters menu in the pause menu.

## Controls

| | Keyboard and mouse | Controller |
|---|---|---|
| Move (hold Left Ctrl to walk) | W A S D | Left stick |
| Fast / strong / critical attack | Left / right / middle mouse, E | X / Y / B (Square / Triangle / Circle) |
| Jump | Space | A (Cross) |
| Block | Shift | Left trigger |
| Force push / grip, saber throw, stun / lightning | F, Q, R | Right trigger, White, Black (L1, R1) |
| Deflect bolts, Force targeting | Hold Shift, move the mouse in circles | Hold block, circle the right stick |
| Pause / back | Escape / Tab | Start / Back |

Keys can be rebound, and the mouse sensitivity and walk speed changed, on the launcher's Controls page
(or in `controls.ini`). Details and controller layouts: [controls](docs/controls.md).

## Documentation

| | |
|---|---|
| [Installing](docs/install.md) | Setup, the folder layout, uninstalling |
| [The launcher](docs/launcher.md) | Play / Install, Settings, Controls, and the mod manager |
| [Linux and Steam Deck](docs/linux.md) | Playing through Proton, with RecompLauncher or Steam (community guide) |
| [Settings](docs/settings.md) | Window, graphics, frame rate, developer options |
| [Controls](docs/controls.md) | Keyboard, mouse and controllers |
| [Console and Characters menu](docs/debug-menu.md) | The console, its cheats, the game's variables and debug displays |
| [Achievements](docs/achievements.md) | The list, and what counts for RecompLauncher's leaderboards |
| [Modding](docs/modding/README.md) | Loose-file mods, dumping assets, textures, character swaps |
| [How it works](docs/architecture.md) | The port's design, for the curious and for contributors |
| [Changelog](CHANGELOG.md) | What changed in each release |
| [All documentation](docs/README.md) | Including research notes on the game's engine |

## Known issues

See the [issue tracker](../../issues) for the current list.

**General**

- 60 fps (`FpsLimit=60`) is experimental: some of the game's logic is timed for 30 fps.
- The PAL releases (France, Germany, Europe) are newer to the port than the North American one: please report anything that
  works on one and not the other.
- Some messages still refer to the Xbox and its controller.
- On Intel integrated graphics (e.g. Iris Xe), lightsaber blades can show away from their hilts. If the laptop also
  has an NVIDIA or AMD graphics card, use it ([troubleshooting](docs/install.md#troubleshooting)).

**Controllers**

- The keyboard and the first controller are both player 1, so Versus and the bonus missions made for two need two
  controllers.
- Controllers other than Xbox (XInput) and PlayStation ones need Steam Input or a similar translator.
- With DS4Windows or Steam Input running, one PlayStation controller can show up as two players. Close it while
  playing, or let it hide the real controller (HidHide).

**Characters**

- Playing as and spawning characters work in story levels only. A character can show at another spot for a moment
  before it is placed, and some missions expect their own character in cutscenes and scripted moments.
- Vader has no breathing after a live change into him in a level without Vader: restart the mission to have it.

**Custom content**

- Characters made on Serra's class with a single saber can turn it the wrong way in a saber lock.
- A custom character's intro or outro now and then does not play.
- On custom maps the computer's fighters have no paths: a wall or a doorway can stop them.
- Most animations (`.bnm` in a level's memory image) cannot be replaced by loose files yet, and loose text resources
  in folders the disc also has (e.g. `gameinfo\`) fail to load.

## Reporting problems

Open an [issue](../../issues/new/choose) with:

- `logs\swrots.log`, next to `swrots.exe` (or `logs\swrots.previous.log` if the game crashed and you have started it
  again since);
- for a problem in the launcher (installing, settings, mods), `logs\launcher.log` instead;
- what you were doing, in which level, and whether it happens every time;
- the version, shown at the bottom of the launcher's menu.

For help, or to share mods, guides and setups that work, use [Discussions](../../discussions). Share only your own
work, never the game's own files.

## Roadmap

- Proper 60 fps and higher (the engine has fixed-step simulation to build on).
- An in-game settings menu, keyboard as its own player for versus modes.
- Nintendo Switch controllers, with their own button prompts.
- More versus fighters from the disc (the framework for Yoda's slot takes more), and a darker player-2
  bust and HUD portrait for Sith Yoda.
- Character tools: spawned characters that follow you (as the first mission's Obi-Wan does), and
  spawning in Versus.
- A photo mode built on the free camera, with the game's own menus.
- Modding tools: a character swap tool, dumping and replacing animations.
- A full playthrough on many machines, and a stable 1.0.

## Building from source

Requires Visual Studio 2022 or newer with the C++ desktop workload, and CMake 3.20 or newer.
The port must be built as 32-bit (the game's code is 32-bit):

```bat
cmake -S . -B build -A Win32
cmake --build build --config Release
```

The result is `build\bin\swrots.exe` and `core.dll`. Run it from there: its launcher opens and installs
the game from your disc image, as described above. See [CONTRIBUTING.md](CONTRIBUTING.md) for the development setup.

## Contributing

Contributions are welcome: code, testing on different hardware, documentation, research into the
game's engine, and mods and modding tools. Read [CONTRIBUTING.md](CONTRIBUTING.md) first; in short,
never add the game's files or code to the repository, and base findings on the game's own executable.

## Legal

HighGround is free software under the [GNU General Public License v3.0 or later](LICENSE). It includes
code adapted from Cxbx-Reloaded (GPL-2.0-or-later) and uses Dear ImGui (MIT); see
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

This is an unofficial fan project. It is not affiliated with, endorsed or sponsored by Lucasfilm,
Disney, LucasArts or The Collective. *Star Wars* and all related names are trademarks of Lucasfilm Ltd.
The game itself is not included and is not distributed by this project; you must own a copy.

## Credits

- **LucasArts** and **The Collective**, who made the game and its engine, *Slayer*.
- **[SWROTS-PC](https://github.com/jedijosh920/SWROTS-PC)** by jedijosh920, the port HighGround is based on (v0.6.0).
- **Cxbx-Reloaded** and its contributors, whose research into the Xbox and its libraries this port builds on, and
  whose shader translation it adapts.
- **Dear ImGui** by Omar Cornut and contributors, for the launcher, the console and the menus the port adds.
