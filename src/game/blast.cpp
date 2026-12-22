// Blasts of the port's own (see blast.h).

#include "game/blast.h"

#include <windows.h>

#include <cmath>
#include <unordered_map>

#include "game/release.h"

namespace swrots::game {

namespace {

constexpr uint32_t kCharacterTransform = 0x150, kCharacterAI = 0x9FC;

template <typename T> T& At(uint8_t* p, uint32_t offset)
{
    return *reinterpret_cast<T*>(p + offset);
}

const float* Position(uint8_t* character)
{
    return reinterpret_cast<const float*>(character + kCharacterTransform + 48);
}

// The game's "is that character my enemy?" (0x18F3F0, thiscall on the character's AI controller (other, flag)); true
// without a controller (a duel's).
bool IsEnemyOf(uint8_t* self, uint8_t* other)
{
    uint8_t* brain = self ? At<uint8_t*>(self, kCharacterAI) : nullptr;
    return !brain || reinterpret_cast<bool(__fastcall*)(uint8_t*, void*, uint8_t*, int)>(uintptr_t(Va(0x0018F3F0)))(brain, nullptr, other, 0);
}

// A blast is the game's IExplosion (class info 0x68E760, as a breakable or a rocket makes one): its properties at
// +0x1E0 (the effect key +0x1F0, the hit callback +0x200, the sound link +0x204, radii, lifetime, explode once), spawned
// (0xA2DE0) where it falls and set off (vfunc +0xA4): the effect, the sound, a damage sphere growing over its lifetime,
// which hands each object it reaches to the callback. The callback hurts its owner's enemies only, through the
// game's own hit (0xA6720: a knock-down reaction from r_environment's EXPLOSION_* rows, the health change after it).
static GAME_VA(kExplosionClass, 0x0068E760);

struct BlastOf {
    uint8_t* owner;
    const char* damageType; // null: an explosion's by distance (EXPLOSION_MEDIUM / _LIGHT)
    float damage;
};
std::unordered_map<uint8_t*, BlastOf> g_Blasts; // blast -> who made it, how it hurts

bool IsCharacter(uint8_t* object)
{
    return reinterpret_cast<bool(__cdecl*)(uint8_t*)>(uintptr_t(Va(0x00089D10)))(object);
}

void __cdecl BlastHit(uint8_t* blast, uint8_t* target, void*)
{
    __try {
        const auto owner = g_Blasts.find(blast);
        uint8_t* self = owner == g_Blasts.end() ? nullptr : owner->second.owner;
        const char* type = owner == g_Blasts.end() ? nullptr : owner->second.damageType;
        if (!target || !IsCharacter(target) || target == self)
            return;
        if (type && owner->second.damage <= 0) // only a look
            return;
        if (self && !IsEnemyOf(self, target))
            return;
        const float* centre = reinterpret_cast<const float*>(reinterpret_cast<uint8_t*(__fastcall*)(uint8_t*, void*)>(
            uintptr_t(Va(0x000F2280)))(blast, nullptr) + 0x30);
        const float* p = Position(target);
        const float d = std::hypot(p[0] - centre[0], p[2] - centre[2]);
        float damage = type ? owner->second.damage : d < 60 ? 60.0f : d < 110 ? 40.0f : 20.0f;
        const auto isA = reinterpret_cast<bool(__fastcall*)(uint8_t*, void*, uint32_t)>(
            (*reinterpret_cast<void* const* const*>(target))[1]);
        if (isA(target, nullptr, Va(0x00249950)) && At<uint8_t>(target, 0x1060)) // a Jedi blocking (as the canister)
            damage /= 2;
        const float from[4] = { centre[0], centre[1] + 720.0f, centre[2], 1.0f };
        reinterpret_cast<int(__cdecl*)(uint8_t*, uint8_t*, const char*, const float*, int, float, bool)>(uintptr_t(Va(0x000A6720)))(
            target, blast, type ? type : d < 60 ? "EXPLOSION_MEDIUM" : "EXPLOSION_LIGHT", from, 0, damage, true);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// The two kinds of text in the properties, as the canister sets them (0x24F1C0): the effect key (+0x10) is an interned
// name (made by 0x222FA0 cdecl (out, text) into a holder of the game's that keeps it, and copied in as it is); the sound
// link (+0x24) a text the constructor made, set with its assign (0x225A10).
void AssignText(uint8_t* field, const char* text)
{
    reinterpret_cast<void(__fastcall*)(void*, void*, const char*)>(uintptr_t(Va(0x00225A10)))(field, nullptr, text);
}

bool SetEffect(uint8_t* field, const char* const* effects, size_t count)
{
    for (size_t i = 0; i < count; ++i) { // the effect manager's check (0x1B3B00): one this level has
        const char* key = effects[i];
        void* name = nullptr; // held, never released: the interned name lives on, as the canister's holder's does
        reinterpret_cast<void*(__cdecl*)(void*, const char*)>(uintptr_t(Va(0x00222FA0)))(&name, key);
        if (name && reinterpret_cast<bool(__cdecl*)(void*)>(uintptr_t(Va(0x001B3B00)))(&name)) {
            *reinterpret_cast<void**>(field) = name;
            return true;
        }
    }
    return false;
}

} // namespace

bool FireBlast(uint8_t* owner, const float at[3], const BlastLook& look)
{
    float m[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, at[0], at[1], at[2], 1 };
    uint8_t* blast = reinterpret_cast<uint8_t*(__cdecl*)(uint32_t)>(uintptr_t(Va(0x000A2DB0)))(kExplosionClass);
    if (!blast)
        return false;
    uint8_t* props = blast + 0x1E0; // as its constructor left them (its texts made), the port's values set
    const bool seen = SetEffect(props + 0x10, look.effects, look.effectCount);
    *reinterpret_cast<void**>(props + 0x20) = reinterpret_cast<void*>(&BlastHit);
    AssignText(props + 0x24, look.sound);
    At<float>(props, 0x28) = 0;            // start radius
    At<float>(props, 0x2C) = look.radius;  // end radius
    At<float>(props, 0x30) = look.push;    // push
    At<float>(props, 0x34) = 60;           // damage (ours: the callback's)
    At<float>(props, 0x38) = 20;
    At<float>(props, 0x3C) = 0.4f;         // lifetime
    props[0x40] = 1;                       // explode once (removed at the end)
    g_Blasts[blast] = { owner, look.damageType, look.damage };
    if (look.made)
        *look.made = blast;
    if (!reinterpret_cast<bool(__cdecl*)(uint8_t*, void*, const float*, int)>(uintptr_t(Va(0x000A2DE0)))(blast, nullptr, m, 1))
        return false;
    reinterpret_cast<void(__fastcall*)(uint8_t*, void*)>((*reinterpret_cast<void* const* const*>(blast))[0xA4 / 4])(blast, nullptr);
    return seen;
}

void ClearBlasts()
{
    g_Blasts.clear();
}

} // namespace swrots::game
