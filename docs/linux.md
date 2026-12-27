# Linux and handheld compatibility

HighGround is a Windows program: the game's own code is 32-bit Windows-style machine code running inside it,
on Direct3D 9. No native Linux build exists, so there is no Linux download: the release's Windows `.zip` runs
through Proton (Steam's compatibility layer) or Wine. There are two ways:

- [with RecompLauncher](#with-recomplauncher), which sets the game up for you;
- [through Steam](#through-steam), as a non-Steam game (a community guide, tested on several devices).

## With RecompLauncher

> Not tested yet on Linux. If it does not work, please [report it](#reporting-a-problem), and use Steam meanwhile.

On Linux, with its Proton option on, [RecompLauncher](https://recomplauncher.com/game/highground) installs the
Windows `.zip` and runs it through Proton. Pick your `.iso` on its setup screen: the game files are installed the
same way, and the settings are on the game's page, as [on Windows](install.md#recomplauncher).

## Coming from the AppImage of 0.3.0

Release 0.3.0 also had an AppImage; later releases do not. It kept everything in
`~/.local/share/HighGround/game/`: `GameData`, `saves`, `mods`, `settings.ini` and `controls.ini`. Close the game
and copy those into the folder that has your new `swrots.exe`. Once the new one works, delete the AppImage,
`~/.local/share/HighGround` and `~/.local/share/applications/highground.desktop`.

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

Include `logs/swrots.log` from the game's folder. It records the Proton (Wine) version, the GPU, the sound output
and the frame rate, so please say which way you used and which Proton too.
