# Changelog

What changed in each release of HighGround, newest first. Downloads are on the
[releases page](https://github.com/Mitoriii/HighGround/releases).

## [Unreleased]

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
- Online, "Back to the room", "Connection Problem" and the lines about the save to join with are in the game's own
  typeface too.
- Online, the Restart and Quit vote's texts are the game's own too, as the menus' descriptions; a copied room code shows
  "Copied" in its place for two seconds.
- Online, two PCs of the same home find each other with a VPN on, and the messages of a failed connection are
  plainer.
- Online, a player's name has 10 characters at most; a longer one is cut.
- **An Online page in the launcher** lists the public rooms. **Join** starts the game and takes you into the room by itself,
  **Copy code** puts the room's code on the clipboard, and a field joins a room by its code.
  `swrots.exe --join=<room code>` does it from a shortcut. With several saves, the launcher asks which one to use.
- Online play needs a save: without one, the launcher's Online page and the game's Online menu say to create it first.
- Online, a player without a name in the settings has the name of the profile loaded, not of the last one saved.
- `/cg_drawPing 1` shows the ping during online play (now hidden by default), and `/cg_lagometer 1` a graph of how good
  the connection is. Both are kept in `settings.ini`.
- **Online chat.** **Y** opens a line, Enter sends it, Escape gives it up; `/say` in the console does it too. Messages show
  in the top left corner for 8 seconds, with the menus' "back" sound, and stay in the console. The key is `Chat` in `controls.ini` and the launcher.
- `/connect <room code>` joins a room from the console, and `/disconnect` leaves it.
- `/cg_drawFPS 1` shows the frames per second alone, as the ping, and is kept in `settings.ini`. What it showed before,
  the engine's debug displays, is `/cg_drawDebug 1`.
- Closing the game's window during an online game no longer ends in a Windows error report.
- No cheats online: a session's start turns them off, and `/helpusobi 1` answers "Cheats cannot be activated."
- Online, a player on the North American disc and one on a PAL disc (France, Germany or Europe) can play together, each with their
  own language. Both need the same version of HighGround.
- Online, the guest sees every Force lightning of the host's, and scenery breaks there as on the host's game.
- Public Rooms need a lobby server: its address goes in `settings.ini` (`Lobby=` under `[Online]`), and the
  server itself is in `lobby/`. Without one, a room is joined with its code.

### The German game

- **The German release is supported** (*Die Rache der Sith*, PAL): install it from its disc image like the others. The
  game then speaks German by itself; the other languages' voices are not on that disc.
- **The game's window has the disc's title:** *La Revanche des Sith* with the French disc, *Die Rache der Sith* with
  the German one.

### Cutscenes

- **The story's movies can be skipped the first time too,** the opening one of a new game included. Start, A or
  Enter pauses the movie and asks whether to skip it, in the game's own pop-up. Movies the game already let you skip
  are skipped at once, as before.

### RecompLauncher

- **More of the game's settings on its RecompLauncher page:** the key bindings, the mouse sensitivity, the game's
  language, Xbox or PlayStation button prompts, and the shape and HUD of true widescreen.
- **An extracted disc image works too:** choose the folder that has `default.xbe`, in RecompLauncher or with
  `swrots.exe --install <folder>`. A full disc image is compared with the known good copies.
- **Updates are left to RecompLauncher** when the game is started from it: HighGround's own launcher then has no
  **Check for update**, and does not tick the Start menu shortcut.
- **The Windows download says so in its name:** `HighGround-<version>-Windows-x64.zip`.

### Linux

- **No more AppImage.** It only ran the Windows program through Proton, which RecompLauncher does not accept as a Linux
  download. Linux and the Steam Deck use the Windows `.zip` through Proton, with RecompLauncher or Steam. If you
  used the AppImage, see [how to keep your saves](https://github.com/Mitoriii/HighGround/blob/main/docs/linux.md#coming-from-the-appimage-of-030).

### Console

- **`/cg_draw2D` and `/cg_drawFPS` work anywhere,** without the cheats: in a mission, in Versus, in a cutscene
  and in the menus. They do not make achievements unranked.

### Characters menu

- **A Characters menu in the pause menu.** With the console's cheats on, a story mission's pause menu has a
  **Characters** row under Quit Mission. It opens a screen in the game's own style, like Settings, to pick a
  class, a costume, a texture set and a body with a **preview of the character** standing in front of yours, then
  to play as it or spawn it (how many, on which side); B goes back to the pause menu. The game stays paused
  meanwhile, and the preview is drawn above the menu. It replaces the developer
  menu's Characters tab. See
  [Console and Characters menu](https://github.com/Mitoriii/HighGround/blob/main/docs/debug-menu.md#characters-menu).
- **`/npc spawn` takes a count and a side.** `/npc spawn ICloneTrooper 5 ally` spawns five at once (up to 10);
  the side is `default` (the class's own, when none is given), `ally`, `neutral`, `enemy` or `riot`. A number
  alone is now the count: a costume by its number is written `costume 2`.
- **The developer menu is gone, its actions are console commands**, under Jedi Outcast's names where it has them:
  `/notarget` (the other characters stop acting), `/give health <100-1000>` (your maximum health), `/g_spskill`
  (difficulty), `/cg_draw2D` (HUD), `/cg_drawFPS` (frame rate), `/debugdisplays`, `/viewpos` (who and where you are,
  your health and Force) and `/meminfo` (memory use). The others were there already: `/god`, `/infiniteforce`,
  `/scale`, `/setforceall`, `/setsaberoffense`, `/sabercolor`, `/timescale`, `/freecam` and `/devmap`.
  `[Debug] DebugMenu` and `MenuKey` are gone too, with the launcher's *Debug menu* switch. Every level's
  optional moves are now loaded with the cheats on, or with `[Debug] OptionalMoves=1`.
- **The console's switches take 1 or 0** instead of on or off, as `/helpusobi` does: `/freecam 1`,
  `/infiniteforce 1`, `/autorestart 0`.
- **`/npc remove` no longer crashes the game now and then.** A removed character could stay in the level's own list
  as an empty entry, and the game stopped a moment later.
- **Changing the character several times in a mission no longer crashes the game.** Each change could break the
  list of what stands in the player's room, and the game stopped a few changes later. Choosing the character you are
  already playing now does nothing.
- **The console's commands work in every mission.** In some, such as the Jedi Temple duel with Serra Keto, the game
  was taken to be in a cutscene all along, and `/npc`, `/god` and others were refused.

### Controls

- **The PlayStation 2 game's own button pictures** with a PlayStation controller: Cross, Circle, Square, Triangle,
  L1, R1, L2, R2, L3 and R3 in the menus, the tips and the HUD, instead of drawn ones.
- **The Controller screen shows a PlayStation controller** when you play with one, in the main menu and in the pause
  menu, with what each of its buttons does in the four configurations.
- **With the keyboard and mouse, the Controller screen lists your keys** and what each one does, as you set them.

### Graphics

- **The enemy picked with the right stick glows blue again.** The game puts a blue glow around the enemy the right
  stick chose for your Force powers, and it was never drawn: the choice was made, but nothing showed it. See
  [Picking a Force target](https://github.com/Mitoriii/HighGround/blob/main/docs/controls.md#picking-a-force-target).
- **A boss's bars in one piece in true widescreen.** With the player's experience bar long enough (Anakin against
  Serra, for one), the end of the frame around the boss's bars was drawn apart from it, near the middle of the screen.
- **Yoda's picture on the Versus select screen after a fresh install.** Green stripes were shown in place of his full
  body: the folder his picture is written to was never created.

### Mods

- **Weapon sounds for custom characters.** A `[WeaponSounds]` section in a character's file gives its weapon its
  own swings, blows, blocks and more, from `.wav` files; other duelists keep the game's. See
  [Custom characters](https://github.com/Mitoriii/HighGround/blob/main/docs/modding/custom-characters.md).
- **A second weapon of its own for custom characters.** `HiltLeft=` in a character's file gives the saber in its left
  hand another hilt than the right one's, on a duelist with two (Serra Keto's moves).
- **Choosing an arena after a duel on a custom map no longer crashes the game now and then.** The arena screen
  looked up the last arena played before the custom maps were on its list.

### Sound

- **Surround sound.** With Windows set to 5.1 or 7.1 (or quadraphonic), the game is no longer folded down to
  stereo: the movies' 5.1 sound track plays on its own speakers (dialogue in the centre, the subwoofer, the
  rear channels), and the sounds of the 3D world are placed all around the camera, behind included, and sent
  to the centre and the subwoofer (its lows only) too. Stereo speakers and headphones sound as before.
  `Surround=0` under `[Audio]` in `settings.ini`, or the launcher's Settings page, keeps stereo. See
  [Settings](https://github.com/Mitoriii/HighGround/blob/main/docs/settings.md).
- **Movie dialogue in the middle.** In stereo, the centre channel and the low effects of the movies' sound
  track were a little louder on the left than on the right.

## [0.3.0] - 2026-12-25

Achievements through RecompLauncher, an AppImage for Linux and the Steam Deck, the right voices for modded
characters in the PAL game, and fixes for a crash, the pause menu and the intro's subtitles.

### Achievements

- **Recomp Achievements.** Started from RecompLauncher, the game now unlocks achievements: one for each story
  mission and single-player bonus mission, and others for fully upgrading Obi-Wan or Anakin, unlocking every
  duelist, arena and piece of concept art, playing a duel or a cooperative mission, and a secret one. Unlocks
  earned with the console's cheats on do not count on the leaderboards. See
  [Achievements](https://github.com/Mitoriii/HighGround/blob/main/docs/achievements.md).

### Mods

- **Custom characters' voices in the PAL game.** In French, Spanish and Italian, a mod's characters said the
  lines of the game's character they are based on instead of their own. Yoda's duel lines were missing too.

### Linux

- **An AppImage.** Releases now come with `HighGround-<version>-x86_64.AppImage` for Linux and the Steam Deck
  ([#5](https://github.com/Mitoriii/HighGround/issues/5)). It holds the Windows program and starts it through
  Proton, which it downloads by itself the first time (or through Wine); the game, saves, settings and mods
  live in `~/.local/share/HighGround`. HighGround is still a Windows program: see
  [Linux](https://github.com/Mitoriii/HighGround/blob/main/docs/linux.md).
- **The game's icon in the applications menu.** Once the game is installed, the AppImage adds a HighGround
  entry to the menu with the game's own icon, made from your copy of the game as on Windows. The AppImage
  file itself has a new icon of the project's own.

### Fixes

- **A crash after a loading screen.** The game could stop just after a level's loading screen (seen in the first
  mission) when it drew once more with a picture it had already freed.
- **No black box behind the intro's subtitles.** In true widescreen (`Widescreen=2`), the subtitles of the story
  movies were drawn on a black box over the picture. They are now drawn on the picture itself.
- **The pause menu no longer stays on screen.** Pressing Start right at the start of a mission could leave the
  pause menu up over the running game, with another opening on top of it at each press.

## [0.2.0] - 2026-12-24

The launcher in five languages, a folder for each mod, a console as in Jedi Outcast and PlayStation button prompts.

### The launcher

- **In five languages.** The launcher now speaks English, French, Italian, German and Spanish. It starts in
  the language of Windows when it has it (English otherwise), and the menu at the foot of the sidebar changes
  the language at any time; the choice is kept in `settings.ini` (`[Launcher] Language=`).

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
