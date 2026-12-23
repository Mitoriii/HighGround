#pragma once

#include <cstddef>
#include <cstdint>

namespace swrots::game {

// A blast of the game's (IExplosion: an effect, a sound, a growing damage sphere) where `at` is, hurting the enemies of
// `owner` only: Force Storm's strikes (borrowedmoves.cpp). Its first effect the level has is shown; false when none is (the
// blast still hurts).
struct BlastLook {
    const char* const* effects = nullptr; // effect keys (IDS_FX_...), the first the level has
    size_t effectCount = 0;
    const char* sound = "exp_canister_small";
    float radius = 150;
    float push = 200;
    const char* damageType = nullptr;     // r_environment's damage type ("Electrified"), null: an explosion's
    float damage = 0;                     // with a damage type
    uint8_t** made = nullptr;             // the blast object made, when wanted (to take it away early)
};
bool FireBlast(uint8_t* owner, const float at[3], const BlastLook& look);

// Every start of the game image: the last start's blasts are gone.
void ClearBlasts();

} // namespace swrots::game
