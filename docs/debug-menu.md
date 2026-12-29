# Console and Characters menu

For cheating, testing and modding: the **console**, always there, and the **Characters menu**, which the cheats
add to a mission's pause menu.

## Console

Press **Shift + ²** (the key left of 1: `²` on a French keyboard, `~` on a US one) in game to slide the console
down over the top half of the picture, as in Jedi Outcast; **²** alone, the same keys or **Esc** slide it back up. While it is
open the game gets no keyboard or mouse input.

- A command starts with a slash: `/help`.
- While a command is typed, the commands it can become are listed under the console, each with its arguments
  and what it does. **Up / Down** move through them and **Tab** takes the highlighted one. Once the name is
  typed, the list keeps that command's arguments in view.
- Commands that act on the running level (`/god`, `/give`, `/npc kill all`, `/sabercolor`...) answer "Unable to run
  this command." outside a mission and during cutscenes, as every cheat does while the cheats are off.
- On an empty line, **Up / Down** recall earlier lines; **Page Up / Page Down** read back.
- Only a few commands work at first. Type **`/helpusobi 1`** to turn the cheats on (`/helpusobi 0` turns them
  off); they stay on until the game is closed, and the console's last line then shows `[cheats]`.

Always available:

| Command | What it does |
|---|---|
| `/helpusobi <1\|0>` | turns the cheats on or off |
| `/help` (or `/cmdlist`) | lists the commands, and every command the game registered |
| `/clear` | empties the console |
| `/screenshot [name]` | saves the game's picture, without the console, to `screenshots\<name>.png` (no name: the date and time) |
| `/cg_draw2D [<0-1>]` | the HUD (the game's `hud`, Jedi Outcast's `cg_draw2D`): 0 hides it, for clean screenshots, 1 shows it, between the two it is see-through; alone, shows the value |
| `/cg_drawFPS [1\|0]` | the frames per second, in the top right corner, online or not (Jedi Outcast's `cg_drawFPS`); alone, shows the setting. Kept in `settings.ini` |
| `/cg_drawDebug [1\|0]` | the engine's own debug displays with its frame rate counter: frame profiler, memory; alone, turns them on or off |
| `/cg_drawPing [1\|0]` | online: the ping in milliseconds, in the top right corner; alone, shows the setting. Kept in `settings.ini` |
| `/cg_lagometer [1\|0]` | online: a graph of how good the connection is, in the top right corner, while a duel or a mission is played (see below); alone, shows the setting. Kept in `settings.ini` |
| `/cg_drawTimer [1\|0]` | the mission's time in the top right corner, online or not: it stands still while the game is paused, cutscenes count, and it starts again from 0 when the mission restarts; alone, shows the setting. Kept in `settings.ini` |
| `/cg_fov [<50-120>]` | how wide the view is: 80, Jedi Outcast's usual value, is the game's own, more shows more (see below); alone, shows the value |
| `/cg_thirdPersonRange [<40-200>]` | how far the camera stands from you: 80 is the game's own, 160 twice as far (see below); alone, shows the value |
| `/bind <key> [<command>]`, `/unbind <key\|all>`, `/bindlist` | a key that runs a command, e.g. `/bind F6 say Well played!` (see below) |
| `/exec <file>` | runs the commands of `<file>.cfg` (see below) |
| `/condump [<file>]` | saves the console's text to `logs\<file>.txt` (`condump.txt` without a name), to join to a bug report |
| `/reconnect` | online: joins the last room again, without its code (Jedi Outcast's `reconnect`); as `/connect`, from the menus only, and only while the room is still open. HighGround forgets the room when it is closed |
| `/connect <room code>` | online: joins the room with that code, as Join Game does (Jedi Outcast's `connect`). Ctrl+V pastes the code. From the menus only: in a mission or a duel it asks to go back to the main menu first |
| `/disconnect` | online: leaves the room or the match, as Back does in the room (Jedi Outcast's `disconnect`) |
| `/say <message>` | online: a chat message to the other player, as with the Chat key (see [controls](controls.md#online-chat)) |
| `/quit` | closes the game |

These work anywhere, without the cheats: in a mission, in Versus, in a cutscene and in the menus (in the very first
moments of the game, before its menus are up, `/cg_draw2D` and `/cg_drawDebug` answer that they are not available yet).
They leave achievements ranked.

The lagometer has a column per frame, the newest at the right. The upper part is how late the other PC's frames come, the
lower part the ping. Green is good, yellow is slow, and a red column means frames were lost.

**The view.** `/cg_fov` and `/cg_thirdPersonRange` change a share of what the game asks for, so its zooms and the cameras
it has for each place keep their look. They act in missions and duels, not in cutscenes, in the menus nor online, and last
until HighGround is closed; `autoexec.cfg` (below) sets them at every start. The camera does not know the walls: far back in
a narrow place, it can go through them. With a wide view, parts of a level the game does not draw can show, black.

**Keys.** `/bind <key> <command>` makes a key run a command, with or without its slash: `/bind F6 say Well played!`. Several
commands are separated by `;` (`/bind F7 timescale 0.3; cg_draw2D 0`), except after `say`, whose message goes to the end of the
line. Keys are named as in [`controls.ini`](controls.md#keyboard-and-mouse), where the binds are kept, under `[Binds]`; Shift,
Ctrl, Alt and the mouse buttons cannot be used. A key the game uses does both, and the console says so. A bound key does
nothing while the console or the chat is open, and a cheat still needs the cheats.

**Files of commands.** `/exec <file>` runs the commands of `<file>.cfg`, a text file next to `swrots.exe`: one command a line,
with or without its slash, `//` at the start of a line for a comment. `autoexec.cfg` is run by itself, once, each time HighGround starts:

```
// my settings
cg_fov 95
cg_drawTimer 1
```

What belongs to the running level (`/timescale`, `/cg_draw2D`, `/god`...) goes back to normal when a level starts, whether it
was typed or came from a file.

Cheats are not available online: hosting or joining a room turns them off, puts back what they changed, and
`/helpusobi 1` answers "Cheats cannot be activated." until the session is over. The pause menu has no Characters entry then
either. (The commands of `SWROTS_COMMANDS`, for `tools/online_test.py`, still run.)

With the cheats on. The first column is what Jedi Outcast calls it, where it has such a command:

| Command | Jedi Outcast | What it does |
|---|---|---|
| `/god` | `god` | you take no damage; again, back to normal |
| `/give health`, `/give force`, `/give all` | `give ...` | fills your health, your Force, or both |
| `/give health <100-1000>` | `give health <n>` | sets your maximum health and fills it (a clone or droid has 50, a Jedi 1000), until the mission restarts |
| `/notarget [1\|0]` | `notarget` | every other character stops acting, your allies too (the game's `aiDisabled`); alone, turns it on or off |
| `/kill` | `kill` | your character falls at once, as by a killing blow (a mission's Game Over) |
| `/setforceall <0-3>` | `setForceAll` | your Force powers' level (the game's `forcelevel` and `forcepowerlevel`) |
| `/setsaberoffense <0-3>` | `setSaberOffense` | your combat moves' level (the game's `combatskilllevel`) |
| `/sabercolor <red\|green\|blue\|purple\|<r> <g> <b>\|off>` | `saberColor` | your saber's colour, its own only, at once (see below) |
| `/npc spawn <class> [<count>] [default\|ally\|neutral\|enemy\|riot] [costume <costume>] [skin <set>] [mesh <mesh>] [scale <size>]` | `npc spawn` | one or several characters (1 to 10) in front of you, at once, on the side you give them (see below) |
| `/npc kill all` | `npc kill all` | every other character of the level falls |
| `/npc remove` | | removes the characters you spawned in this level |
| `/npc list` | | every character in the level: side, AI controller, health, distance, target |
| `/playermodel [<class>\|- [<costume>] [skin <set>] [mesh <mesh>\|off]\|off]` | `playermodel` | plays story levels as another character, costume, texture set or body (see below) |
| `/timescale [<speed>]` | `timescale` | the game's speed: 1 normal, 0.5 half |
| `/g_spskill [<0-3>]` | `g_spskill` | the difficulty (the game's `difficultyLevel`); alone, shows it |
| `/debugdisplays [1\|0]` | | the engine's debug displays: frame profiler and memory; alone, turns them on or off |
| `/viewpos` | `viewpos` | your class and costume, position and facing, health and Force |
| `/meminfo` | `meminfo` | the Xbox memory the game uses (of the 128 MiB the port gives it), other memory it allocated, and the characters spawned in this level |
| `/devmap [<map>]`, `/map <custom map>` | `devmap`, `map` | the game restarts into the developer map: an empty, lit, flat floor under the sky with nothing on it but you; with a map's name, a [custom map](modding/custom-maps.md) on it |
| `/map <mission or arena>`, `/dir maps` | `map`, `dir maps` | starts one of the game's missions or Versus arenas; `/dir maps` lists them. The start of a name is enough when only one has it (`/map m05`). It starts without your saved game: nothing you do there is saved, and the menus ask for your saved game again afterwards. An arena is a duel, Anakin against the computer's Obi-Wan (`/versus` picks other fighters, on the developer map or a custom one) |
| `/thereisnospoon` | `thereisnospoon` | slow motion for four seconds, then the speed it was |
| `/map_restart` | `map_restart` | restarts the running mission (as the pause menu's Restart Mission does) |
| `/cvarlist [text]` | `cvarlist` | lists every variable (name, type, current value), or those whose name contains `text` |
| `/set <variable> <value>`, `/get <variable>`, `/toggle <variable>` | `set` | changes, shows or flips one of the game's variables, e.g. `/set hud 0` |
| `/infiniteforce [1\|0]` | | your Force stays full; alone, says whether it does |
| `/scale [<size>] [spawned]` | | your size (or the last spawned character's): `/scale 2` a giant, 1 your own |
| `/freecam [1\|0]` | | the free camera (see below); alone, turns it on or off |
| `/versus <class> <class> [map <map>] [rounds <n>]` | | a Versus duel, you against the computer, on the developer map or a [custom map](modding/custom-maps.md#in-versus) |
| `/duelist [<slot> <class>]` | | lists the versus select screen's fighters, or puts a character class in a slot (see below) |
| `/variants <class>` | | lists a character class's costumes and texture sets |
| `/meshes [text]` | | lists the character bodies on the disc and under `mods\` (those containing the text) |
| `/autorestart [1\|0]` | | whether a `/playermodel` change applies at once during a mission: live, or by restarting it (on by default) |
| `/unlockprofile` | | the game's developer cheat: unlocks everything in the signed-in profile (story, fighters, arenas, bonus missions, concept art); the game saves it with the profile, so back up `saves\` first to keep your progress |
| `/peek <hex offset> [count]`, `/team [spawned] [<hex teams>]`, `/findrefs [spawned]` | | research: your character's raw fields, teams and AI data, and where the game keeps pointers to a character |
| `/synctest [<distance> [<every>] \| off]` | | netplay's rollback check: every `<every>` frames, back `<distance>` frames and played again; the checksums must come out the same (results in the log, see [netplay](research/netplay.md#phase-1-synctest)); alone, its state |
| anything else | | runs through the game's own console: the game's commands |

Jedi Outcast's `noclip` and `undying` have no equivalent in this game: `/freecam` flies the view without moving
you. Its `notarget` hides you from the enemies; this game has no such switch, so here every character stands idle.
Command names can be typed in capitals or not.

The rest of this page writes the commands by the port's own names, which the console understands too, except
`player`: typed, it is `/playermodel` only (`/playermodel IVader`). `spawn` is `/npc spawn`, `despawn` is `/npc remove`, `characters` is `/npc list`,
`saber` is `/sabercolor`, `restart` is `/map_restart`, `listvars` is `/cvarlist`, `memory` is `/meminfo`. Typed in the console they
need the slash and the cheats like any other (`/spawn IVader`).

### Variables

`/cvarlist` lists the game's own variables and `/set` changes them, at once: `/set forcelevel 2` and
`/set forcepowerlevel 2` are the two that `/setforceall` sets together. To set them at every start, put them in `mods\vars_xbox.cfg`
(`name=value`, one per line). The full list with descriptions is in
[engine variables](research/engine-variables.md).

`[Debug] DebugDisplays=1` in `settings.ini` shows the debug displays from the start, as `/debugdisplays 1` does.

### The developer map

`/devmap` restarts the game into an empty, lit, flat floor under the sky (22,500 × 10,800 units), with nothing on it
but you (Anakin; `/playermodel` picks another character); its loading screen is a plain dark one (or a custom map's
own picture). Spawn characters there (`/npc spawn`) to test anything without a mission's scripts, enemies or walls in
the way. `/devmap <map>` puts a [custom map](modding/custom-maps.md) on it. The port builds it as the level loads,
from the bonus mission *Grievous Survival*'s own files; `/map_restart` keeps it. How it is made:
[levels](research/levels.md#the-developer-map).

### Versus fighters

Yoda has his own cell on the versus select screen, after Random, with his name, title and bust; he
fights like any fighter (he is always unlocked, and Random can pick him), with Anakin's intro and
win cameras (the disc has none of his own). He was made for fighting clones and droids, so he has
no reactions of his own for most of what a duelist does to him and uses Anakin's; the port gives him
his own block reaction for a duelist's blows (Anakin's blocks left him floating), wherever he plays.
Some reactions can still look off. In Yoda against Yoda, player 2 is a dark "Sith" Yoda
with a red saber, as the game's own fighters have a different look against themselves; the port
makes his darker textures from the normal ones. Yoda is otherwise untouched. He has no full-body
picture on the disc, so the arena screen shows his bust (both players' are the normal bust). The
port loads him from the Jedi Temple level's PAK only for duels he is in.

Besides Yoda, the select screen has the game's nine fighters, slots 0-8: `IAnakin`, `IObiwan`, `IDooku`, `IGrievous`,
`IMace`, `ISerra`, `ICinDrallig`, `IVader`, `IOldObiwan`. `duelist <slot> <class>` puts another
character class in a slot until the game is closed. For example, `duelist 0 IYoda`, then choose
Anakin in Versus: Yoda fights instead. The arenas do not contain Yoda; the port loads him from the
Jedi Temple level's PAK (see [how loading works](modding/how-loading-works.md#what-the-port-changes)).
The select screen still shows the slot's original portrait, and a character without duel cameras
of its own (the intro and win shots) uses those of the character whose slot it took. `duelist` refuses class names the game
does not know. A character in another's slot uses the first of its variants whose model is on the
disc (e.g. the battle droid's `hordeBattleDroid`), for both players; characters without a combat
moveset may not work as fighters.

### Playing as another character

Any story level can be played as another character, in any of its costumes, texture sets or in
another character's body. The **Characters menu** (below) does it with lists and a preview; the `player` command
does the same from the console. The choice lasts until the game is closed, and applies to every
level you play.

```
player <class> [<costume>] [skin <set>] [mesh <mesh>|off]
player - mesh <mesh>       each level's own character, in another body
player off                 back to each level's own character
player                     shows the current choice
```

| Example | What you get |
|---|---|
| `player IVader` | Vader, in Order 66 or anywhere else |
| `player IAnakin duel` | Anakin without robe or hood (his Mustafar outfit), also in Order 66, where he normally wears his cloak |
| `player ICloneTrooper horde skin 1` | a 501st horde trooper (blue markings) |
| `player IObiwan mesh anakinduel` | Obi-Wan's moves in Anakin's duel outfit |
| `player - mesh obi` | each level's own character, in Obi-Wan's body |
| `player IYoda` | Yoda (his blocks are his own; some other reactions borrow Anakin's) |

**When it applies.** During a mission, a change happens at once, where you stand: the new character
replaces yours as if the level had started with it (camera, controls, health and Force bars and HUD
portrait follow it; your old character is removed from the level, not hidden). Your health carries over as a
share of the new character's maximum (half stays half), and *Back to normal* gives the level's
character its own maximum back. The console prints
`changed at once`. When that cannot be done, it prints why and restarts the mission with the new
character instead, as the pause menu's Restart Mission does: from the mission's start, not your last
checkpoint. That happens when a spawned character's class already wore the body in this level (see
*Spawning*), or for a class without a body on the disc. `autorestart 0` (or `[Debug] AutoRestart=0` in `settings.ini`) keeps
the mission running instead; the change then applies from the next level start or restart
(`restart`). Outside a mission (in the menus, or while a level loads) a change simply waits for the
next level.

**Classes.** A class is the character's behaviour: its moves, weapons, health and AI, e.g. `IAnakin`,
`IObiwan`, `ICloneTrooper`, `IBattleDroid`, `IYoda`. The Characters menu lists the classes that have
costumes; the game knows more (`player` refuses names it does not know). Characters a level does
not contain are loaded from other levels' PAKs, like versus fighters (see
[how loading works](modding/how-loading-works.md#what-the-port-changes)). Missions may expect their
own character in cutscenes and scripted moments, and some classes were never made to be played:
they may lack moves, or not respond to every control. A class with no body on the disc is refused:
`ICommanderCody` (only his portraits are left; his model, definition and moves were cut, and he
crashes the game whatever body he wears) and `IPoggle` (a static model, no skeleton).

**Costumes.** Each class has a list of costumes (the game's "Mesh Choice"); `variants <class>` lists
them by number and name:

```
> variants IAnakin
  IAnakin's costumes (player IAnakin <name or number>):
   0  Anakin                   Anakin\Anakin
   1  Anakin_Duel              AnakinDuel\AnakinDuel
   2  Anakin_Cloak             Anakincloak\Anakincloak
   3  Anakin_Hood_Down         AnakinHoodDown\AnakinHoodDown
   ...
```

A costume can be given by its number, its name, or a part of its name: the shortest name containing
it wins, so `duel` is `Anakin_Duel` rather than `Anakin_NPC_Duel`. Without one, the player wears the
costume the level picks (Anakin's cloak in Order 66). Some costumes the game lists were cut and their
models are not on the disc (Sidious, Emperor, Luke, Commander Cody, dirty Obi-Wan, the male padawan;
marked in the list); those fall back to the usual costume. A class whose usual costume was cut gets
the first one that is on the disc (the battle droid's `hordeBattleDroid`).

**Texture sets (skins).** Some classes have alternative textures, which the levels pick for each
character they place (the game's "Starting texture set"). The clone trooper's first set is the
**501st**'s blue markings of the Jedi Temple levels; its plain textures are the 212th's orange of
Utapau. `skin 1` (or `skin var01`) picks the first set, `skin 0` the plain textures; without `skin`
the plain textures are used. `variants <class>` lists a class's sets. Only first sets have textures
on the disc:

| Class | Set 1 (`_var01`) textures on the disc |
|---|---|
| `ICloneTrooper` | horde trooper (501st), sniper (`cloneSniperNewMesh`) |
| `IBlazeTrooper` | sky trooper |
| `IBattleDroid` | horde battle droid |
| `IGrappleDroid` | grapple droid |

The stormtrooper, buzz droid, clone walker, flying battle droid and Commander Cody list sets too, and
the clone and stormtrooper a second one, but no textures for them are on the disc: those look
plain. A set's textures are loaded from whichever level has them (a 501st trooper works on Utapau).

**Meshes (bodies).** `mesh <mesh>` dresses the player in any character body while keeping the class's
moves. `meshes` lists them (`meshes obi`: those containing "obi"); a mesh is named by its folder,
its file or `folder\file` (`obi`, `obi\obi`). Only bodies are offered: the disc's other character
meshes (dismembered limbs, debris, vehicles, the lightning effect) crash the game as a body and are
refused. A body made for one character has its skeleton's animations bound for that character; on
another class the game rebuilds that binding (into `cache\disc\`, safe to delete), and the few
animations no character has (a cut part of Anakin's force jump) borrow a neighbouring one. You wear
your own copy of another class's body, so the level's characters in that body (the clones, when you
wear the clone trooper body) keep their own animations. Bodies
shaped like the class's look right (any human on a Jedi); others may stretch or twist (C-3PO on
Anakin works, but moves like Anakin). `mesh off` goes back to the costume's own body.

**Your own meshes.** Put a mesh with its textures under `mods\meshes\chars\<folder>\` and it appears in
`meshes` and the Characters menu; name it `<folder>` or `<folder>\<file>`. A mesh without its textures
is drawn plain green. See [swapping characters](modding/swapping-characters.md) for how a mesh
names its textures.

**Saber colour.** `saber red` (or `green`, `blue`, `purple`, or any colour as `saber 255 128 0`) gives
the player's saber its own colour at once, without a restart; other characters keep theirs, and
power-ups no longer change it, nor do the scripted parts of a level that colour the sabers themselves (the
Mustafar duel's cutscenes and saber locks). It lasts until the game is closed (`saber off` gives the game's colours
back from the next level start). The four names are the game's own tuned colours. Only characters
with sabers (the Jedi-like classes) take it. The game's own `sabercolor` (below) is different: it
redefines a colour for every saber that has it, so `sabercolor blue 255 0 0` turns every blue saber
red, and the power-up's brighter blade (which is not one of the four colours) shows the original
colour while it lasts.

**Spawning.** `spawn <class> [<count>] [<side>] [costume <costume>] [skin <set>] [mesh <mesh>]` puts a
character in front of you, facing you, in the running mission at once: `spawn IVader`,
`spawn ICloneTrooper 5 ally` (five clones on your side, in a row), `spawn ICloneTrooper horde skin 1`
(a 501st trooper), `spawn IObiwan duel`, `spawn IAnakin mesh stormtrooper` (Anakin's moves in a
stormtrooper's body, worn as its own copy, so the level's characters in that body keep theirs). It is loaded from another level if this one lacks it (a short pause
the first time), and fights for its class's side with its own AI (clones and droids attack Jedi, Jedi
fight clones: that is `default`, which needs no typing), or for the side you give it: `spawn IBattleDroid ally` fights for you, `spawn
ICloneTrooper enemy` against you. The count is 1 to 10 for one command. A number alone is the count, so a
costume by its number is written `costume 2`; a costume's name needs no keyword. A side is the game's own: an ally fights the level's enemies and
they fight it, an enemy fights you and your allies. `neutral` attacks no one and no one attacks it,
until it is hit: then it riots. `riot` attacks everyone, and everyone attacks it. `scale <size>` makes it bigger or smaller (`spawn IVader scale 3`). `characters` lists every character in the level with its side, AI controller, health, distance
and what it is attacking. Spawned characters stay until the mission restarts or the level changes, or until
`despawn` removes them (those still in the level, the dead ones too if their bodies remain). Tested with
100 at once (about 7 MiB more memory, no errors); large crowds lower the frame rate. A spawn
whose costume's body another class wore earlier in this
level as its own costume is refused: a body's animation binding is built for the classes in it and
stays for the level. Bodies you wear as another class are your own copies, so they never get in the
way.

**Silent spawns.** A spawned character has no sounds of its own: the game sets up a character class's sounds only
while the level loads, so a class spawned later plays none. Its saber still hums and swings when it swings, but
the clashes when it blocks and the hits when it is struck are silent, and so are its voice and footsteps. The
level's own characters (and you) keep theirs, and so does a spawn of a class the level has (a clone trooper where
the level has clone troopers).

**Every move, in every level.** A level normally loads only the moves its own characters use: in a
level without lightsaber duels, a hero you spawn (and your own Jedi against him) would lack the duel
moves: blocks against a lightsaber, the clashes that lead to a saber lock, some specials. With the
cheats on, every level loaded from then on has all of its characters' optional moves (or always, with
`[Debug] OptionalMoves=1`, see [settings](settings.md)), so duels look and play as in the duel levels anywhere.

**Versus.** `player` and `spawn` are for story levels: Versus creates its fighters its own way, so
there they do nothing (a change waits for the next story level). Use `duelist` (above) to choose the
fighters.

**If something goes wrong.**

- *Nothing happens after Play as this character or `player`*: look at the lines the command printed (at the
  bottom of the Characters menu, or in the console). An unknown class, costume or set is refused there.
- *The game freezes or crashes on a combination*: close it; the choice is not saved, so the next start
  is normal. A crash leaves `logs\swrots.log` with the details (and `logs\Message.log`, the game's
  own error report). If a restart cannot stop the game, the port starts the game process again,
  which takes longer but keeps your choice.
- *Plain green body*: the mesh's textures are missing (your own mesh without its `.stx` files).
- *The HUD portrait is the missing-texture pattern or another character's*: the game has portraits
  for twelve characters only (Anakin, Obi-Wan, Dooku, Grievous, Mace, Serra, Cin Drallig, Vader, old
  Obi-Wan, Yoda, Cody and the bodyguard); the port loads them from another level if need be.

How it works, with addresses: [characters](research/characters.md).

### Free camera

`freecam` detaches the view from the game's camera, starting where it was, and lets you fly it
anywhere; the player stands still (your input goes to the camera), and the game keeps running as
it was. The game's camera effects -- the shake of a hit, the zoom of a fight -- are kept off the
flown view; outside the free camera they are as always. Close the console to fly. `freecam` again
(or `freecam 0`) gives the view and the controls back. It is off again after a level change or
restart. How it works: [the camera system](research/camera-system.md).

| | Keyboard and mouse | Controller |
|---|---|---|
| Look | Mouse | Right stick |
| Move | W A S D | Left stick |
| Up / down | E or Space / Q or Ctrl | RB / LB |
| Faster / slower while held | Shift / Alt | RT / LT |
| Base speed | Mouse wheel | D-pad up / down |

For screenshots, freeze the game and hide the HUD first: `set timeScale 0` and `set hud 0` (and
`set timeScale 1`, `set hud 1` afterwards). The camera flies on real time, so it moves with the game
frozen. `hud 0` hides the HUD but not the on-screen tips. `screenshot` then saves the picture to
`screenshots\` without the console or the menus in it.

Some of the game's commands:

- `sabercolor <blue|green|red|purple> <r> <g> <b>` redefines a blade colour (0-255 each), e.g.
  `sabercolor blue 255 128 0` makes blue blades orange.
- `setbind`, `addbind`: controller bindings, as in `binds_xbox.cfg`.

Not everything works: the Xbox release removed a lot of the developer-only code, so some variables
(debug drawing such as `saberdebug`) and commands exist but do nothing.

## Characters menu

Playing as another character and spawning characters, with a preview, on a controller. Turn the cheats on in the
console (`/helpusobi 1`), then pause a story mission: **Characters** is the row under *Quit Mission* (it is not
there without the cheats, in Versus or in two-player missions). It opens a screen of the pause menu, like
*Settings* or *Combat*: the same bars, font, sounds and prompts. B goes back to the pause menu, Start goes on
with the game.

The character you are picking stands in front of yours, on the right of the picture, and changes with the rows; it
is not there for a class or costume whose body is not on the disc, nor when the level has too little memory left
for it. It is drawn above the menu, which does not cover it, and is removed when you leave. The game stays paused
while the screen is up: only the preview moves. What you spawn stands in its place, and starts to act once you go on
with the game.

| | Controller | Keyboard |
|---|---|---|
| Move through the rows | D-pad or left stick | the same keys as in the pause menu |
| Change a row's value (held: faster and faster) | D-pad left / right | the same |
| Ten values at once | LT / RT (or the shoulder buttons) | the keys bound to them |
| Do what a row says | A | the same as in the pause menu |
| Turn the previewed character, bring it nearer or farther | Right stick | the mouse, or the keys bound to it |
| Back to the pause menu | B | the same as in the pause menu |

The rows (in the game's language):

- **Class**: the classes that have costumes, without the `I` their names start with (`IVader` is *Vader*).
  *The level's* keeps each level's own character.
- **Costume**: the picked class's costumes, as in `variants`; *Default* is the costume the level picks.
- **Textures**: the class's texture sets, if it has any (`_var01` is the clone trooper's 501st).
- **Mesh**: every character body on the disc and under `mods\`. *The costume's* keeps the costume's body.
- **Play as this character** runs the `player` command for the picks. Your character changes at once, where
  you stand (or, when that cannot be done, the mission restarts with it: see *When it applies* above).
  **The level's own character** is `player off`: it gives you back the character the mission is meant to be played
  with, and is greyed out while you are playing it. **At once** is `autorestart`: at *No*, the change waits for the
  next level start.
- **How many** (1 to 10) and **Side** (*Default*: its class's own; *Ally*, *Neutral*, *Enemy*, *Riot*), then
  **Spawn**: `spawn` with the picks, where the preview stands. **Remove the spawned** is `despawn`.

What a command answered (the choice, or why it was refused) is shown for a few seconds on the line under the rows,
and in the console. Using the menu makes achievements unranked until the game is closed, as the cheats already do.

## How it works (for contributors)

`src/debug/console.cpp`, `src/debug/menu.cpp`, `src/debug/charmenu.cpp`, `src/game/pausemenu.cpp`; addresses in `src/game/game.h`.

- The engine console object (console.cpp in the game, vtable 0x55FF58) is created at startup and kept at
  `[[0x66F7A4]+0x48]`. Its `Execute(line, echo)` (slot +0x04) splits the line, looks the first word up
  in the command table and runs the command's handler.
- The Xbox build keeps the command handling but stubs out the rest:
  - The print methods (+0x50 engine string, +0x54 C string) do nothing; the port points them at its log.
  - The global console pointer `0x65E360` that the commands print through is never set; the port sets it.
  - `help` and `listvars` enumerate through stubbed table methods, and `set` calls a stubbed registry
    method (+0x08). The port implements these itself from the registry's working parts: find (+0x04),
    set (+0x1C, as `vars_xbox.cfg` uses) and the variable objects' Get / TypeName methods.
- Console tables (variables at console +0x1C, commands at +0x2B4) are hash tables of 37 buckets of
  `{value, name, next}` nodes.
- Commands are queued and run on the game thread after a frame is presented. A line typed in the console goes
  through `RunTyped` first (the slash, the cheats, Jedi Outcast's names); the Characters menu
  queues the port's commands as they are.
- New port commands go in `RunPortCommand`, those with a typed form only in `RunTyped` (`src/debug/console.cpp`);
  `kTyped` lists what can be typed, for the suggestions.
- The Characters menu keeps the AI off while it is up, so `/notarget` typed over it changes what the menu gives back
  (`SetAiDisabled`).
- The character commands (`player`, `variants`, `meshes`, `restart`, `autorestart`, `duelist`) need no
  engine console object, so they also run while it does not exist (in the menus' early life, during
  loading). The Characters menu builds `player` and `spawn` commands and queues them the same way.
- The pause menu's Characters row (`pausemenu.cpp`) is added to the level's `interfc\pausescreen.xml` as it
  loads: a copy of the Quit Mission row, its bar and its veils, one row lower, with handlers of the port's
  own registered with the HUD. They are the game's Resume Game, bar and veil handlers with a draw of their
  own: each frame it draws the row, and links it into the rows' Up / Down ring, only while the cheats are on.
  Chosen, the row goes to its screen as the game's Settings row does.
- The Characters screen (`charscreen.cpp`) is a screen of the game's menu system: the port adds it to the level's
  list of menu screens and makes it from the game's own Settings screen as the level loads, with rows of its own.
  `charmenu.cpp` is what the rows say and do. The game cannot draw a model inside a menu, so the preview is a real
  character of the level, spawned neutral in front of the player and seen through a camera the port places
  (`game::SetCameraOverride`). The level stays paused: only the preview, and for a few frames what was just spawned
  or played, is updated (`game::UpdateWhilePaused`). The pause's blur alone is lifted while the screen is up.
- The preview is drawn above the menu by marking its pixels in the stencil (`d3d::DrawAboveMenus`), which the menu's
  draws then leave alone. What it has see-through, such as a lightsaber's glow, marks nothing and stays under the menu.
