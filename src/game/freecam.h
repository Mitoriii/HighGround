#pragma once

namespace swrots::game {

// Free camera (the `freecam` console command). At every boot, after the image is loaded; every
// reboot (level change, restart) turns it off.
void InstallFreeCamera();

// Detaches the view from the game's camera (from the next frame, where the game camera was) and
// holds player 1's input back from the game, or gives both back.
void SetFreeCamera(bool on);
bool FreeCameraOn();
// An adjustment of the game camera's placement outside a flight (a duel's on a custom map): called once a frame
// with the game's placement and the field of view; true when it changed `rows`. Null for none.
using CameraAdjuster = bool (*)(float rows[16], float fov);
void SetCameraAdjuster(CameraAdjuster adjuster);
// A second adjustment of the same kind, made after that one and outside a flight too: the Characters menu's view
// of its preview. Null for none.
void SetCameraOverride(CameraAdjuster adjuster);

} // namespace swrots::game
