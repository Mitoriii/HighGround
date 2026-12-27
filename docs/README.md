# Documentation

## Playing

- [Installing](install.md): setup from your disc image, the folder layout, uninstalling
- [The launcher](launcher.md): Play / Install, Settings, Controls, updates, the mod manager and the format of
  a mod
- [Linux, Steam Deck and handhelds](linux.md): through Proton, with RecompLauncher or Steam
- [Settings](settings.md): `settings.ini`: window, graphics, frame rate, developer options
- [Controls](controls.md): keyboard, mouse and controllers, `controls.ini`
- [Achievements](achievements.md): Recomp Achievements with RecompLauncher, the list and what counts
- [Console and Characters menu](debug-menu.md): the console and its cheats, the game's variables and debug displays, and playing
  as any character (class, costume, texture set, body)

## Modding

- [Modding overview](modding/README.md)
- [Getting started](modding/getting-started.md): the `mods\` folder and useful config overrides
- [Dumping assets](modding/dumping-assets.md): extracting the files a level loads
- [Replacing textures](modding/replacing-textures.md)
- [Swapping characters](modding/swapping-characters.md): a worked example
- [Replacing weapons](modding/replacing-weapons.md): lightsaber hilts, worked through with Anakin's Episode III hilt
- [Replacing music](modding/replacing-music.md): music tracks, their fixed lengths, and a level's own track
- [Adding versus fighters](modding/adding-versus-fighters.md): a select-screen slot of its own, as Yoda has
- [Custom characters](modding/custom-characters.md): new fighters from `mods\characters` (model, voice, sabers,
  Force, intro), in Versus and the Characters menu
- [Custom maps](modding/custom-maps.md): new maps from `mods\maps` for Versus and the developer map
- [How loading works](modding/how-loading-works.md): level archives and what the port changes
- [File formats](modding/file-formats.md): PAK, STX, MSH and more

## Development

- [How it works](architecture.md): the port's design
- [Contributing](../CONTRIBUTING.md): setup, rules, debugging tools
- [Symbol tools](../tools/symbols/README.md): reconstructing names for the game's functions

## Research

Notes on the game's engine, from its own executable and from related games.

- [Engine variables](research/engine-variables.md): every console variable and command, launch
  arguments, the mission list, what the retail build left out
- [Indiana Jones and the Emperor's Tomb](research/indiana-jones.md): the same engine, with symbol maps
- [The PS2 version](research/ps2-build.md): what its disc contains that the Xbox one does not
- [The versus roster](research/versus-roster.md): how Yoda became a versus fighter, with addresses
- [Characters](research/characters.md): classes, costume lists, texture sets (the 501st), bodies and
  animation bindings, with addresses
- [The camera system](research/camera-system.md): from the master camera to the screen, camera effects,
  the free camera
- [Two players](research/two-players.md): how the game handles a second player (its slots, HUD, camera and death),
  cutscenes and the pause menu
- [Netplay](research/netplay.md): online Versus and Cooperative (in progress): the design, and SyncTest
- [Levels](research/levels.md): how a level is built (the level file, collision brushes, sectors, lights, objects),
  and a developer test map made from one
