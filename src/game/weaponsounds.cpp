#include "game/weaponsounds.h"

#include <windows.h>

#include <algorithm>
#include <cstring>

#include "audio/audio.h"
#include "core/log.h"
#include "core/patch.h"
#include "game/customchars.h"
#include "game/release.h"

namespace swrots::game {
namespace {

// Every saber shares the game's saber sounds (wep_ls_*): a character's events, its saber going on and off and the
// blows it lands play the same samples whoever it is. For a custom character with weapon sounds of its own, the
// sound still starts as the game means (place, volume, end), only its samples are the mod's (audio::PlayInstead).

// A sound of an object starts: thiscall (index, ...), ret 0x1C. Sound +0x10 its name, or its path with a "*"; +0x18 and
// +0x1C its instances (the count, their pointers), each with the object it belongs to (+0x1C, a handle).
GAME_VA(kPlaySound, 0x000EF870);
constexpr uint8_t kPlaySoundBytes[] = { 0x56, 0x57, 0x8B, 0x7C, 0x24, 0x0C };
GAME_VA(kObjectByHandle, 0x000A31F0); // cdecl (handle): the object, or null
using PlayFn = int(__fastcall*)(uint8_t*, void*, int, int, int, float, float, int, int);
PlayFn g_Play = nullptr;

// A blow that lands plays its sound where the struck character reacts (its +0x444 the kind of its body): the call has
// the attacker in ebx, the struck one in esi. Inside, the sample chosen starts through a cdecl call.
GAME_VA(kHitSoundCall, 0x0015AA92);
GAME_VA(kHitSound, 0x0016F210);
GAME_VA(kHitSampleCall, 0x0016F3B1);
GAME_VA(kHitSample, 0x000AAA00);
using SampleFn = int(__cdecl*)(uint8_t*, void*, int, int);
uint32_t g_HitSoundTarget = 0, g_HitReturn = 0;
uint8_t* g_Attacker = nullptr; // during that call
uint8_t* g_Struck = nullptr;

// The mod's sound for a game sound of `object`, the next in turn; null for the game's own.
const audio::Sample* OwnSound(const uint8_t* object, const char* name)
{
    if (!object || !name)
        return nullptr;
    const char* file = std::strrchr(name, '\\');
    file = file ? file + 1 : name;
    if (_strnicmp(file, "wep_ls_", 7) == 0)
        file += 7;
    else if (_strnicmp(file, "wep_lightsaber_", 15) == 0) // two sabers meeting: "wep_lightsaber_block_01"
        file += 15;
    else
        return nullptr;
    if (_strnicmp(file, "dble_", 5) == 0) // the double-bladed sabers'
        file += 5;
    const CustomCharacter* custom = CustomSoundOwner(object);
    if (!custom)
        return nullptr;
    const WeaponSound* best = nullptr;
    for (const WeaponSound& s : custom->weaponSounds)
        if (_strnicmp(file, s.name.c_str(), s.name.size()) == 0 && (!best || s.name.size() > best->name.size()))
            best = &s;
    if (!best)
        return nullptr;
    static const bool trace = GetEnvironmentVariableA("SWROTS_AUDIO_TRACE", nullptr, 0) != 0;
    const size_t i = best->turn++ % best->samples.size();
    if (trace)
        LOG_INFO("Weapon sounds: %s's %s is its %s, %zu of %zu", custom->className.c_str(), name, best->name.c_str(),
            i + 1, best->samples.size());
    return best->samples[i];
}

int __fastcall PlayHook(uint8_t* sound, void*, int index, int a, int b, float c, float d, int e, int f)
{
    const uint8_t* owner = nullptr;
    if (*reinterpret_cast<const int*>(sound + 0x18) > 0) {
        const uint8_t* instance = **reinterpret_cast<uint8_t***>(sound + 0x1C);
        owner = reinterpret_cast<uint8_t*(__cdecl*)(uint32_t)>(uintptr_t(kObjectByHandle))(
            *reinterpret_cast<const uint32_t*>(instance + 0x1C));
    }
    audio::PlayInstead(OwnSound(owner, *reinterpret_cast<const char* const*>(sound + 0x10)));
    const int result = g_Play(sound, nullptr, index, a, b, c, d, e, f);
    audio::PlayInstead(nullptr);
    return result;
}

// The file name of the first of a hit sample's variations: they follow its records (+0x48, 0x18 bytes each, their count
// at +0x40). Its own name (+0x3C) is no use: several share one ("Block1_High": saber blocks and punches alike).
const char* HitSampleName(const uint8_t* sample)
{
    const int count = *reinterpret_cast<const int*>(sample + 0x40);
    return count > 0 && count <= 16 ? reinterpret_cast<const char*>(sample + 0x48 + count * 0x18) : nullptr;
}

int __cdecl HitSampleHook(uint8_t* sample, void* where, int a, int b)
{
    const char* name = HitSampleName(sample);
    const audio::Sample* own = OwnSound(g_Attacker, name);
    if (!own && name && _strnicmp(name, "wep_lightsaber_block", 20) == 0)
        own = OwnSound(g_Struck, name); // two weapons meet: the one that blocks sounds as well
    audio::PlayInstead(own);
    const int result = reinterpret_cast<SampleFn>(uintptr_t(kHitSample))(sample, where, a, b);
    audio::PlayInstead(nullptr);
    return result;
}

__declspec(naked) void HitSoundHook()
{
    __asm {
        mov g_Attacker, ebx
        mov g_Struck, esi
        pop g_HitReturn
        call dword ptr [g_HitSoundTarget]
        mov g_Attacker, 0
        mov g_Struck, 0
        push g_HitReturn
        ret
    }
}

bool CallsTo(uint32_t site, uint32_t target)
{
    const uint8_t* code = reinterpret_cast<const uint8_t*>(uintptr_t(site));
    int32_t rel;
    std::memcpy(&rel, code + 1, 4);
    return code[0] == 0xE8 && site + 5 + uint32_t(rel) == target;
}

} // namespace

void InstallWeaponSounds()
{
    g_Attacker = g_Struck = nullptr;
    const auto& customs = CustomCharacters();
    if (std::none_of(customs.begin(), customs.end(), [](const CustomCharacter& c) { return !c.weaponSounds.empty(); }))
        return;
    if (!MatchesCode(kPlaySound, kPlaySoundBytes, sizeof kPlaySoundBytes) || !CallsTo(kHitSoundCall, kHitSound) ||
        !CallsTo(kHitSampleCall, kHitSample)) {
        LOG_WARN("Weapon sounds: the game's sound calls are not as expected; custom characters keep the game's");
        return;
    }
    static uint8_t* stub = [] { // once: the port's memory outlives the game's reboots
        uint8_t* s = AllocStub(sizeof kPlaySoundBytes + 5);
        std::memcpy(s, reinterpret_cast<const void*>(uintptr_t(kPlaySound)), sizeof kPlaySoundBytes);
        s[sizeof kPlaySoundBytes] = 0xE9;
        const int32_t rel = int32_t(kPlaySound + sizeof kPlaySoundBytes) -
            int32_t(uintptr_t(s) + sizeof kPlaySoundBytes + 5);
        std::memcpy(s + sizeof kPlaySoundBytes + 1, &rel, 4);
        return s;
    }();
    g_Play = reinterpret_cast<PlayFn>(stub);
    g_HitSoundTarget = kHitSound;
    PatchJump(kPlaySound, reinterpret_cast<const void*>(&PlayHook));
    PatchCall(kHitSoundCall, reinterpret_cast<const void*>(&HitSoundHook), 5);
    PatchCall(kHitSampleCall, reinterpret_cast<const void*>(&HitSampleHook), 5);
}

} // namespace swrots::game
