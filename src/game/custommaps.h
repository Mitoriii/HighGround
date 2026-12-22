#pragma once

#include <string>
#include <vector>

#include "game/devmapbuild.h"

namespace swrots::game {

// Maps of mods' own (docs/modding/custom-maps.md): a folder under mods\maps\ with a map.ini makes a map the dev map
// can be (its model in the place of the floor's, its collision boxes), a Versus arena (its two lines) or walked in (`devmap <map>`). The map's own coordinates are turned and moved so that the
// middle between its lines is the dev map's middle and the heroes' line faces the villains' along +z.

struct CustomMap {
    std::string id;            // its folder's name, e.g. "cantina"
    std::string name;          // as shown, e.g. "MOS EISLEY CANTINA"
    bool versus = true;        // on Versus' Select Arena screen (Modes=, yes when left out)
    std::string modelFolder;   // under meshes\, e.g. "maps\cantina\"
    std::string modelName;     // e.g. "cantina"
    uint32_t vertices = 0;     // the model's vertex count (its baked light has one entry per vertex)
    std::string skyFolder, skyName; // its sky's model (Sky=), drawn as the level's sky backdrop; empty: none
    float floor = 0;           // the height of the model's floor (its own y)
    bool hasKillHeight = false;
    float killHeight = 0;      // a fighter below it (its own y) dies, as in a fall into the void (KillHeight=)
    float heroes[2] = {}, villains[2] = {}; // the lines' middles (x, z)
    std::vector<DevMapBox> boxes;           // in the map's own coordinates (cy from its y 0), yaw in radians
    std::vector<uint8_t> brushes;           // its Brushes file: BSP trees in the level's format, its own coordinates
    // its light ([Lighting]): negative: the dev map's
    float ambient[3] = { -1, -1, -1 }, characterAmbient[3] = { -1, -1, -1 };
    float lightScale = 1.0f;
    float playerAmbient[3] = { -1, -1, -1 }; // PlayerAmbient=, else CharacterAmbient's
    float farClip = 0;                       // FarClip=; 0: the dev map's
    std::vector<DevMapLayout::Light> lights; // [PointLights]: its own coordinates (y from its floor)
    std::vector<uint32_t> bakedLight; // a colour a vertex, from its Baked file
    std::string music;         // its track: a music slot of the game's (e.g. mus_m13_templebattle01_lp), empty: none
    std::wstring musicFile;    // the track's file (<map folder>\<slot>.hwx)
    // its place in the dev map: own coordinates (x, z) -> the dev map's
    float yaw = 0, middle[2] = {};
    // its collision boxes in the dev map (centre, half size, turn about y), for the sight lines below
    struct Wall {
        float centre[3], half[3], yaw;
    };
    std::vector<Wall> walls;
};

// Each start of the game image, before the dev map: reads mods\maps\*\map.ini.
void InstallCustomMaps(const std::wstring& mods);

const std::vector<CustomMap>& CustomMaps();
// The maps Versus' Select Arena screen offers (Modes=), in CustomMaps' order.
std::vector<const CustomMap*> VersusMaps();
// A map by its id (case-insensitive), or null.
const CustomMap* FindCustomMap(const std::string& id);

// A point of the map's own (x, z) in the dev map.
void CustomMapToWorld(const CustomMap& map, float x, float z, float& worldX, float& worldZ);

// Whether the line between two points of the dev map passes none of the map's collision boxes (the cameras
// keep out of its walls).
bool CustomMapLineOfSight(const CustomMap& map, const float a[3], const float b[3]);

// Puts the map in a dev map layout: its model, where it stands, its collision boxes.
void ApplyCustomMap(const CustomMap& map, DevMapLayout& layout);

} // namespace swrots::game
