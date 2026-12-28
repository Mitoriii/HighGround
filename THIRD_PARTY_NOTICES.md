# Third-party notices

HighGround is licensed under the GNU General Public License v3.0 or later ([LICENSE](LICENSE)). It
contains or is derived from the following third-party work.

It is a modified version of an earlier project released under the same licence, changed since
22 December 2026.

## Cxbx-Reloaded

<https://github.com/Cxbx-Reloaded/Cxbx-Reloaded> -- GNU General Public License v2.0 or later.
Copyright (c) the Cxbx and Cxbx-Reloaded authors.

Adapted in this project (each file says so in its header):

- `src/d3d/hlsl.cpp` -- from Cxbx-Reloaded's vertex and pixel shader HLSL templates
- `src/d3d/pshader.cpp` -- register combiner (pixel shader) decoding, following `XbPixelShader.cpp` / `PixelShader.cpp`
- `src/d3d/vshader.cpp` -- vertex program decoding and HLSL generation, following `XbVertexShader.cpp` / `VertexShader.cpp`
- `src/d3d/xd3d.h` -- Xbox Direct3D type layouts, from `XbD3D8Types.h`

`src/game/sdk_symbols.inc` (addresses of the Xbox library functions in the game's executable) was
generated with the help of Cxbx-Reloaded's symbol scanner results for this title.

These files are used under the "or any later version" option of their licence, as part of a work
licensed under the GPL v3.0 or later.

## Dear ImGui

<https://github.com/ocornut/imgui> -- MIT License, Copyright (c) 2014-2025 Omar Cornut.
Included in `third_party/imgui/` (version 1.91.9b) with its licence text in
[third_party/imgui/LICENSE.txt](third_party/imgui/LICENSE.txt).

## Recomp Achievements

<https://github.com/elripalda/RecompAchievements> -- Recomp Achievements License 1.0, Copyright (c) 2026 Ripalda.
Its library is included in `third_party/rl_achievements/` (the repository's `sdk/` at commit 493eca8) with its
licence text in [third_party/rl_achievements/LICENSE](third_party/rl_achievements/LICENSE). That licence lets an
open-source game use the library under the game's own licence; it is used here under the GPL v3.0 or later.

It contains cJSON (MIT License, Copyright (c) 2009-2017 Dave Gamble and cJSON contributors) and the runtime of
rcheevos (MIT License, Copyright (c) RetroAchievements.org), each with its licence text in its folder under
`third_party/rl_achievements/third_party/`.

## umu-launcher

<https://github.com/Open-Wine-Components/umu-launcher> -- GNU General Public License v3.0.
Not in this repository: the Linux AppImage of a release includes its `umu-run` (version 1.4.4, unmodified),
to run the program through Proton. Its licence text is the same as [LICENSE](LICENSE).

## Microsoft Windows components

The port uses Direct3D 9, the Direct3D shader compiler, XAudio2, XInput and other components that
are part of Windows. They are not included in this repository or its releases.

## The game

*Star Wars: Episode III - Revenge of the Sith* is (c) Lucasfilm Entertainment Company Ltd. and was
developed by The Collective and published by LucasArts. The only part of the game included in this
project is fourteen 32x32 button pictures from its PlayStation 2 version (`src/game/ps2_buttons.inc`), shown with a
PlayStation controller; they remain their owners' and are not covered by this project's licence. Star Wars and related names are trademarks of Lucasfilm Ltd. This project is not affiliated
with or endorsed by them.
