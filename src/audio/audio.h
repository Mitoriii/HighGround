#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace swrots::audio {

// Points DirectSound library globals at runtime-owned data (call once the game
// image is mapped).
void InitXboxGlobals();

// A developer tool's copy of the final mix (before the output volume): interleaved float samples, or null for that
// many frames of silence; called on the audio thread. Null for none.
using MixTap = void (*)(const float* samples, unsigned frames, unsigned channels, unsigned sampleRate);
void SetMixTap(MixTap tap);

// Whether the game's sound goes out in surround (the device has rear speakers and [Audio] Surround is on)
// rather than stereo. Opens the audio device if it is not open yet.
bool SurroundOutput();

// A mod's sound: 16-bit PCM.
struct Sample {
    unsigned channels = 0, sampleRate = 0;
    std::vector<uint8_t> data;
};
// Reads a .wav (16-bit PCM, mono or stereo), once for each path; null (and `error`) when it is not one. Never freed.
const Sample* LoadSample(const std::wstring& path, std::string& error);
// Until called again with null: a one-shot sound buffer the calling thread starts plays this instead of its own
// samples, that time only (its place, volume, pitch and end stay the game's).
void PlayInstead(const Sample* sample);

// Stops all sound output (used when the game restarts itself).
void Silence();

// The game rebooted in-process: destroys every buffer and stream it created (they point
// into its memory) and forgets its pending stream callbacks.
void ResetForReboot();

} // namespace swrots::audio
