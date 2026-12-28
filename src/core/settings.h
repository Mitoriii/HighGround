#pragma once
// Player settings (graphics, display, sound, frame rate), kept in settings.ini next to
// the executable. Read at startup; Save() writes the current values
// back, for in-game option menus.

#include <string>

namespace swrots {

struct Settings {
    // Display
    int width = 1280;         // window client size (ignored in fullscreen)
    int height = 720;
    bool fullscreen = false;  // borderless window covering the monitor
    bool vsync = false;
    bool stretch = false;     // fill the window, ignoring the aspect ratio (no black bars)
    // Rendering
    int resolutionScale = 0;  // internal resolution = Xbox resolution (640x480) x this, 1-8; 0 = auto
    int widescreen = 1;       // 0: 4:3 pillarbox; 1: 16:9 (the game renders anamorphic widescreen);
                              // 2: true widescreen at any shape (21:9, 32:9...): the game's 4:3 picture
                              //    extended at the sides (Hor+), the HUD at the screen's edges
    float aspectRatio = 0.0f; // Widescreen=2: the picture's shape (width / height); 0 = the screen's or window's
    bool hudAnchor = true;    // Widescreen=2: HUD pieces near the sides follow the screen's edges; off: all centred
    float hudAspect = 0.0f;   // Widescreen=2: the HUD keeps within this shape, centred (e.g. 16:9); 0 = the whole width
    int anisotropy = 16;      // texture filtering, 1 (off) - 16
    bool bloom = true;        // the game's full-screen bloom (soft glow around bright areas)
    // Audio
    bool surround = true;     // with rear speakers (Windows set to 5.1, 7.1...): each sound to its own speaker
                              // and 3D sounds around the listener; off, or without them: stereo
    // Game
    int fpsLimit = 30;        // 30 (original) or 60 (experimental)
    std::string language = "Auto"; // the console language the game sees: Auto (the disc's: French for the French
                              // release, German for the German one, English otherwise), English, French, German,
                              // Italian or Spanish
    int buttonPrompts = -1;   // on-screen buttons: -1 the last device used, 0 the controller's, 1 the keyboard's,
                              // 2 a PlayStation controller's, 3 an Xbox controller's
    // Online
    bool drawFps = false;     // [Display]: the frames per second in the top right corner (/cg_drawFPS)
    bool drawTimer = false;   // [Display]: the mission's time in the same corner (/cg_drawTimer)
    bool drawPing = false;    // the ping in a corner during an online game (/cg_drawPing)
    bool lagometer = false;   // the connection's graph (/cg_lagometer)
};

const Settings& GetSettings();
// The same, to change them (the launcher's settings page); SaveSettings() writes them.
Settings& EditSettings();
// A shape (width / height) as settings.ini writes it ("16:9", "2.390", "Auto" for 0).
std::string RatioText(float value);

// The shape (width / height) of the picture the game is shown at: 4:3, 16:9, or with Widescreen=2 the
// chosen or detected shape (never narrower than 4:3). Fixed once read.
float PictureAspect();
// Widescreen=2 and a picture wider than 4:3: the frame is extended at the sides (see d3d/d3d.h).
bool TrueWidescreen();

// Loads `path` (creating it with defaults if missing); later Save() calls write there.
void LoadSettings(const std::wstring& path);
void SaveSettings();
// An online match plays with the host's gameplay settings (in memory): while `own` is set, SaveSettings writes this
// PC's own gameplay settings from it, never the host's.
void SetOwnGameplaySettings(const Settings* own);

} // namespace swrots
