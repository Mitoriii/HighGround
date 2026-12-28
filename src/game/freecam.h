#pragma once

namespace swrots::game {

// Free camera (the `freecam` console command). At every boot, after the image is loaded; every
// reboot (level change, restart) turns it off.
void InstallFreeCamera();

// Detaches the view from the game's camera (from the next frame, where the game camera was) and
// holds player 1's input back from the game, or gives both back.
void SetFreeCamera(bool on);
bool FreeCameraOn();
// The game camera's latest placement (rows right, up, forward, position; up is +Y) and the field of view it
// gave the renderer (0 when not seen yet), as shown (with any adjustment below). False before the game has
// placed it.
bool GameCameraPlacement(float rows[16], float& fov);
// The player's own view, as Jedi Outcast's cg_fov and cg_thirdPersonRange: 80 for both is the game's own, more is wider
// and farther. A share of what the game asks for, so its zooms and its cameras of each place keep their own look. In
// play only: not in cutscenes, in the menus nor online. Kept until HighGround is closed.
constexpr float kViewDefault = 80.0f;
constexpr float kLeastFov = 50.0f, kMostFov = 120.0f, kLeastRange = 40.0f, kMostRange = 200.0f;
void SetViewFov(float fov);
float ViewFov();
void SetViewRange(float range);
float ViewRange();
// An adjustment of the game camera's placement outside a flight (a duel's on a custom map): called once a frame
// with the game's placement and the field of view; true when it changed `rows`. Null for none.
using CameraAdjuster = bool (*)(float rows[16], float fov);
void SetCameraAdjuster(CameraAdjuster adjuster);
// A second adjustment of the same kind, made after that one and outside a flight too: the Characters menu's view
// of its preview. Null for none.
void SetCameraOverride(CameraAdjuster adjuster);

} // namespace swrots::game
