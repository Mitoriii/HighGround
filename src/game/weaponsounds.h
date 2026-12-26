#pragma once

namespace swrots::game {

// A custom character's own weapon sounds ([WeaponSounds] in its file, see customchars.h): each start of the game
// image, after InstallCustomCharacters, hooks the places the game starts its saber sounds from.
void InstallWeaponSounds();

} // namespace swrots::game
