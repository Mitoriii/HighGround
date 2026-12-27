// The arena's props in client/server netplay (see props.h).

#include "net/props.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <unordered_map>
#include <vector>

#include "core/log.h"
#include "core/patch.h"
#include "kernel/kernel.h"
#include "net/duelstate.h"
#include "game/release.h"
#include "game/game.h"

namespace swrots::net {

namespace {

static GAME_VA(kObjectById, 0x000A31F0); // cdecl (instance id): the object manager's object, or null
static GAME_VA(kDestroyObject, 0x000A2FE0); // cdecl (object): its tear-down (vfunc +0x1CC), then the manager's Delete
static GAME_VA(kKillObject, 0x000A2F60); // cdecl (object, killer, hit, always): told it dies first (vfunc +0x194: a
                                         // breakable's blast, debris and broken mesh), then the same unless it stays
constexpr uint32_t kBroken = 0x449;      // IBreakable: broken already (its broken mesh may stay)
constexpr uint32_t kMatrix = 0x150;             // an object's place (IObject: 0xF2280 gives it)
static GAME_VA(kVtablesFrom, 0x0055F660); // .rdata
static GAME_VA_END(kVtablesTo, 0x00612BC8);
static GAME_VA(kCodeFrom, 0x00011000);
static GAME_VA(kCodeTo, 0x004FEB00);

uint8_t* ObjectById(uint32_t id)
{
    return reinterpret_cast<uint8_t*(__cdecl*)(uint32_t)>(uintptr_t(kObjectById))(id);
}

// An object's class name (vtable slot 3: a function returning it, as every object class has).
bool ClassNameRaw(uint8_t* object, char (&out)[48])
{
    out[0] = 0;
    __try {
        const uint32_t vtable = *reinterpret_cast<const uint32_t*>(object);
        if (vtable < kVtablesFrom || vtable >= kVtablesTo || (vtable & 3))
            return false;
        const uint32_t fn = reinterpret_cast<const uint32_t*>(uintptr_t(vtable))[3];
        if (fn < kCodeFrom || fn >= kCodeTo)
            return false;
        const char* name = reinterpret_cast<const char*(__fastcall*)(uint8_t*, void*)>(uintptr_t(fn))(object, nullptr);
        if (!name || uintptr_t(name) < kVtablesFrom || uintptr_t(name) >= game::kDataEnd)
            return false;
        size_t i = 0;
        for (; i + 1 < sizeof(out) && name[i]; ++i)
            out[i] = name[i];
        out[i] = 0;
        return i > 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReadMatrix(const uint8_t* object, float (&m)[16])
{
    __try {
        std::memcpy(m, object + kMatrix, sizeof(m));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool WriteMatrix(uint8_t* object, const float (&m)[16])
{
    __try {
        std::memcpy(object + kMatrix, m, sizeof(m));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool DestroyRaw(uint8_t* object)
{
    __try {
        reinterpret_cast<void(__cdecl*)(uint8_t*)>(uintptr_t(kDestroyObject))(object);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// A breakable (IBreakable, IVaderBreakable: the game's only two), broken or not.
bool BrokenRaw(const uint8_t* object)
{
    __try {
        return object[kBroken] != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// A breakable's death (vfunc +0x194; info: the killer, whether it goes, the hit). On a Versus guest a level's own
// breaks at the host's word only: any other death is refused, as the game refuses one of a broken one.
static GAME_VA(kVaderBreakableDies, 0x002A0EC0);
static GAME_VA(kBreakableDies, 0x000BD790);
using DiesFn = void(__fastcall*)(uint8_t*, void*, uint8_t*);
DiesFn g_VaderBreakableDies = nullptr, g_BreakableDies = nullptr;
ULONGLONG g_HeldAt = 0;      // when the guest last applied the host's (0: never; old: no duel any more)
uint8_t* g_Breaking = nullptr; // the one broken at the host's word now

bool KeepsWhole(const uint8_t* object)
{
    return g_HeldAt && object != g_Breaking && GetTickCount64() - g_HeldAt < 250 &&
        !(*reinterpret_cast<const uint32_t*>(object + 4) & 0x40000000u);
}

void __fastcall VaderBreakableDiesHook(uint8_t* object, void*, uint8_t* info)
{
    if (KeepsWhole(object))
        info[4] = 0;
    else
        g_VaderBreakableDies(object, nullptr, info);
}

void __fastcall BreakableDiesHook(uint8_t* object, void*, uint8_t* info)
{
    if (KeepsWhole(object))
        info[4] = 0;
    else
        g_BreakableDies(object, nullptr, info);
}

DiesFn HookDeath(uint32_t at, const uint8_t* bytes, uint32_t length, DiesFn hook)
{
    if (!game::MatchesCode(at, bytes, length)) {
        LOG_WARN("Online: a breakable's death is not as expected at %08X; the guest's break by themselves", at);
        return nullptr;
    }
    uint8_t* stub = AllocStub(length + 5); // its first instructions, then the rest of it
    std::memcpy(stub, reinterpret_cast<const void*>(uintptr_t(at)), length);
    stub[length] = 0xE9;
    const int32_t rest = int32_t(at + length) - int32_t(uintptr_t(stub) + length + 5);
    std::memcpy(stub + length + 1, &rest, 4);
    PatchHook(at, reinterpret_cast<const void*>(hook));
    return reinterpret_cast<DiesFn>(stub);
}

// Broken as by a blow of nobody's: its blast, its debris.
bool BreakRaw(uint8_t* object)
{
    g_Breaking = object;
    __try {
        const uint32_t hit[16] = {}; // (its +4, the attacker, is read by a breakable whose blast hurts only that one)
        reinterpret_cast<bool(__cdecl*)(uint8_t*, uint8_t*, const void*, bool)>(uintptr_t(kKillObject))(object, nullptr,
            hit, false);
        g_Breaking = nullptr;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_Breaking = nullptr;
        return false;
    }
}

// The candidates of a memory range: aligned dwords that look like an object's vtable, whose object (there) the
// object manager knows by the id it holds (+4).
void ScanRange(uintptr_t from, size_t size, std::vector<uint8_t*>& out)
{
    __try {
        const uintptr_t to = from + size;
        for (uintptr_t a = (from + 3) & ~uintptr_t(3); a + 8 <= to; a += 4) {
            const uint32_t v = *reinterpret_cast<const uint32_t*>(a);
            if (v < kVtablesFrom || v >= kVtablesTo || (v & 3))
                continue;
            const uint32_t first = *reinterpret_cast<const uint32_t*>(uintptr_t(v));
            if (first < kCodeFrom || first >= kCodeTo)
                continue;
            const uint32_t id = *reinterpret_cast<const uint32_t*>(a + 4);
            if (!id || (id & ~0x40000000u) > 0x00FFFFFF) // (a level's own; those made during it: from 0x40000000)
                continue;
            if (ObjectById(id) == reinterpret_cast<uint8_t*>(a))
                out.push_back(reinterpret_cast<uint8_t*>(a));
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

std::vector<uint8_t*> ScanObjects()
{
    std::vector<uint8_t*> objects;
    for (const auto& [base, size] : kernel::GameMemoryRegions())
        ScanRange(base, size, objects);
    std::sort(objects.begin(), objects.end());
    objects.erase(std::unique(objects.begin(), objects.end()), objects.end());
    return objects;
}

// The classes synced: what the Force lifts, what breaks, what lies loose on the ground or moves on its own.
bool IsProp(const char* name)
{
    static const char* const kWords[] = { "Graspable", "Breakable", "GroundObject", "MovingProp", "Crate", "Barrel" };
    for (const char* w : kWords)
        if (std::strstr(name, w))
            return true;
    return false;
}

uint32_t IdOf(const uint8_t* object)
{
    uint32_t id = 0;
    __try {
        id = *reinterpret_cast<const uint32_t*>(object + 4);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return id;
}

// The host's props.
struct Prop {
    uint8_t* object = nullptr;
    uint32_t id = 0;
    char cls[48] = {};
    float last[16] = {};
    uint32_t changedAt = 0; // the frame it last moved (+1; 0 never)
    uint32_t goneAt = 0;    // the frame it was found gone (+1; 0 there)
    bool breakable = false;
    uint32_t brokenAt = 0;  // a breakable: the frame it was found broken, still there (+1; 0 whole)
};
std::vector<Prop> g_Props;
bool g_Scanned = false;
size_t g_Next = 0; // the round of moved props sent
uint32_t g_Sent = 0, g_GoneSent = 0;

void ScanPropsLocked()
{
    g_Props.clear();
    g_Next = 0;
    const ULONGLONG start = GetTickCount64();
    const std::vector<uint8_t*> objects = ScanObjects();
    std::map<std::string, int> classes;
    for (uint8_t* o : objects) {
        Prop p;
        if ((IdOf(o) & 0x40000000u) || !ClassNameRaw(o, p.cls) || !IsProp(p.cls)) // (a level's own: the same ids)
            continue;
        p.object = o;
        p.id = IdOf(o);
        p.breakable = std::strstr(p.cls, "Breakable") != nullptr;
        if (!ReadMatrix(o, p.last))
            continue;
        ++classes[p.cls];
        g_Props.push_back(p);
    }
    std::string list;
    for (const auto& [name, n] : classes)
        list += " " + name + " x" + std::to_string(n);
    LOG_INFO("Online: %zu prop(s) among %zu objects (%llu ms):%s", g_Props.size(), objects.size(),
        GetTickCount64() - start, list.c_str());
    g_Scanned = true;
}

bool Moved(const float (&a)[16], const float (&b)[16])
{
    for (int i = 0; i < 16; ++i)
        if (std::fabs(a[i] - b[i]) > (i >= 12 ? 0.05f : 0.002f))
            return true;
    return false;
}

// The guest's: the host's latest place of each prop, and those taken away.
struct Remote {
    float matrix[16];
    uint32_t at; // the frame it came
};
std::unordered_map<uint32_t, Remote> g_Remote;
std::unordered_map<uint32_t, uint32_t> g_Gone; // id -> the frame it came (taken away here once)
uint32_t g_Applied = 0, g_Destroyed = 0, g_Broken = 0;
// One gone or broken on the host's game is so here this many frames later: the guest's game plays the same fight a
// little behind (at its blow, then), and breaks it as the game does (BreakRaw).
constexpr uint32_t kBreakAfter = 4;
// Among the ids gone: one broken whose broken mesh stays (a level's own ids have no such bit).
constexpr uint32_t kStays = 0x80000000u;

} // namespace

void PropsReset()
{
    g_Props.clear();
    g_Scanned = false;
    g_Remote.clear();
    g_Gone.clear();
}

bool PropsCapture(uint32_t frame, PropState* props, int& count, uint32_t* gone, int& goneCount)
{
    count = goneCount = 0;
    if (!g_Scanned)
        ScanPropsLocked();
    const uint32_t now = frame + 1;
    for (Prop& p : g_Props) {
        if (p.goneAt)
            continue;
        float m[16];
        if (ObjectById(p.id) != p.object || !ReadMatrix(p.object, m)) {
            p.goneAt = now;
            LOG_INFO("Online: prop %u (%s) gone", p.id, p.cls);
            continue;
        }
        if (p.breakable && !p.brokenAt && BrokenRaw(p.object)) {
            p.brokenAt = now;
            LOG_INFO("Online: prop %u (%s) broken, still there", p.id, p.cls);
        }
        if (Moved(m, p.last)) {
            std::memcpy(p.last, m, sizeof(m));
            p.changedAt = now;
        }
    }
    // moved within the last second (sent again while it moves and a little after: a lost message is made good)
    const size_t n = g_Props.size();
    for (size_t k = 0; k < n && count < kPropsPerMsg; ++k) {
        Prop& p = g_Props[(g_Next + k) % n];
        if (p.goneAt || !p.changedAt || now - p.changedAt > 60)
            continue;
        props[count].id = p.id;
        std::memcpy(props[count].matrix, p.last, sizeof(p.last));
        ++count;
        if (count == kPropsPerMsg)
            g_Next = (g_Next + k + 1) % n;
    }
    for (const Prop& p : g_Props)
        if (p.goneAt && now - p.goneAt < 180 && goneCount < kGonePerMsg)
            gone[goneCount++] = p.id;
    for (const Prop& p : g_Props)
        if (!p.goneAt && p.brokenAt && now - p.brokenAt < 180 && goneCount < kGonePerMsg)
            gone[goneCount++] = p.id | kStays;
    g_Sent += uint32_t(count);
    g_GoneSent += uint32_t(goneCount);
    return count || goneCount;
}

void PropsReceive(uint32_t frame, const PropState* props, int count, const uint32_t* gone, int goneCount)
{
    for (int i = 0; i < count; ++i) {
        Remote& r = g_Remote[props[i].id];
        std::memcpy(r.matrix, props[i].matrix, sizeof(r.matrix));
        r.at = frame;
    }
    for (int i = 0; i < goneCount; ++i)
        g_Gone.emplace(gone[i], frame);
}

void InstallProps()
{
    static const uint8_t kVaderBytes[] = { 0x56, 0x8B, 0xF1, 0x8A, 0x86, 0x17, 0x05, 0x00, 0x00 };
    static const uint8_t kBytes[] = { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0 };
    g_HeldAt = 0;
    g_VaderBreakableDies = HookDeath(kVaderBreakableDies, kVaderBytes, sizeof(kVaderBytes), &VaderBreakableDiesHook);
    g_BreakableDies = HookDeath(kBreakableDies, kBytes, sizeof(kBytes), &BreakableDiesHook);
}

void PropsApply(uint32_t frame, bool hostBreaks)
{
    g_HeldAt = hostBreaks ? GetTickCount64() : 0;
    for (auto it = g_Remote.begin(); it != g_Remote.end();) {
        if (frame - it->second.at > 90) { // still where the host's last was: the game's own now
            it = g_Remote.erase(it);
            continue;
        }
        if (uint8_t* o = ObjectById(it->first)) {
            if (WriteMatrix(o, it->second.matrix))
                ++g_Applied;
        }
        ++it;
    }
    for (auto& [id, at] : g_Gone) {
        if (at == ~0u)
            continue; // taken away already
        if (frame - at < kBreakAfter)
            continue;
        const uint32_t own = id & ~kStays;
        uint8_t* o = ObjectById(own);
        char cls[48] = {};
        if (o)
            ClassNameRaw(o, cls);
        if (o && std::strstr(cls, "Breakable") && !BrokenRaw(o)) {
            const bool ok = BreakRaw(o);
            ++g_Broken;
            LOG_INFO("Online: prop %u (%s) broken as on the host's game%s", own, cls, ok ? "" : ": could not be");
            o = ObjectById(own);
        }
        if (o && !(id & kStays)) {
            const bool ok = DestroyRaw(o);
            ++g_Destroyed;
            LOG_INFO("Online: prop %u (%s) gone on the host's game: %s", own, cls, ok ? "taken away" : "could not be");
        }
        at = ~0u;
        if (!(id & kStays))
            g_Remote.erase(own);
    }
}

void PropsTraceGuest(uint32_t frame)
{
    if (!g_Scanned)
        ScanPropsLocked();
    if (frame % 30)
        return;
    const uint32_t now = frame + 1;
    for (Prop& p : g_Props) {
        if (p.goneAt == ~0u)
            continue; // told
        if (g_Gone.count(p.id)) {
            p.goneAt = ~0u;
        } else if (ObjectById(p.id) != p.object) {
            if (!p.goneAt)
                p.goneAt = now;
            else if (now - p.goneAt > 180) {
                LOG_INFO("Online: prop %u (%s) broken here alone", p.id, p.cls);
                p.goneAt = ~0u;
            }
        }
    }
}

std::string PropsStats()
{
    char line[160];
    std::snprintf(line, sizeof(line), "props: %zu found, %u places and %u gone sent; %u places applied, %u broken, %u taken away",
        g_Props.size(), g_Sent, g_GoneSent, g_Applied, g_Broken, g_Destroyed);
    return line;
}

namespace {

// A Cooperative mission's characters (other than the players). A level's own keep their instance id on both games;
// those spawned during the mission have ids from 0x40000000 on, given in order to every object made (each blaster bolt
// takes one), so not the same on both games: their key is their class and their rank among that class's spawned ones
// (the same spawns, in the same order, on both games: the players' places decide them).
constexpr uint32_t kSpawnedIds = 0x40000000;
struct Character {
    uint8_t* object = nullptr;
    uint32_t id = 0;
    uint32_t key = 0;
};
std::unordered_map<uint32_t, Character> g_CharById;
std::unordered_map<uint32_t, uint32_t> g_CharIdByKey;
std::map<std::string, uint32_t> g_SpawnRank;
std::vector<uint32_t> g_CharOrder; // the ids, for the host's turns
bool g_CharsScanned = false;
uint32_t g_StaticMax = 0, g_SpawnedMax = kSpawnedIds, g_CharFrames = 0;
size_t g_CharNext = 0;

std::vector<std::pair<uintptr_t, size_t>> g_Regions; // the game's memory (a character's +0x434 read only inside it)

bool Inside(const uint8_t* object, size_t bytes)
{
    const uintptr_t a = uintptr_t(object);
    for (const auto& [base, size] : g_Regions)
        if (a >= base && a - base <= size && bytes <= size - (a - base)) // (no wrap: 0xFFFFFFFF is no pointer)
            return true;
    return false;
}

uint32_t ClassHash(const char* name)
{
    uint32_t h = 2166136261u;
    for (; name && *name; ++name)
        h = (h ^ uint8_t(*name)) * 16777619u;
    return h;
}

void AddCharacter(uint8_t* o, uint32_t id, const uint8_t* p1, const uint8_t* p2)
{
    if (!o || !id || o == p1 || o == p2 || g_CharById.count(id) || !Inside(o, 0x438))
        return;
    // its behaviour (+0x434) in the game's memory too, before IsCharacter reads its vtable
    if (!Inside(*reinterpret_cast<uint8_t* const*>(o + 0x434), 4) || !IsCharacter(o))
        return;
    char cls[48];
    ClassNameRaw(o, cls);
    uint32_t key = id;
    if (id & kSpawnedIds) {
        const uint32_t rank = g_SpawnRank[cls]++;
        key = 0x80000000u | (ClassHash(cls) & 0x7FFF) << 16 | (rank & 0xFFFF);
    }
    g_CharById[id] = { o, id, key };
    g_CharIdByKey[key] = id;
    g_CharOrder.push_back(id);
    if (g_CharById.size() < 300)
        LOG_INFO("Online: character %u (%s) followed as %08X", id, cls, key);
}

// The ids after the last known (`from` to `to`), in order.
void ProbeIds(uint32_t from, uint32_t to, uint32_t& max, const uint8_t* p1, const uint8_t* p2)
{
    for (uint32_t id = from; id < to; ++id) {
        uint8_t* o = ObjectById(id);
        if (!o)
            continue;
        max = std::max(max, id);
        AddCharacter(o, id, p1, p2);
    }
}

} // namespace

void CharactersReset()
{
    g_CharById.clear();
    g_CharIdByKey.clear();
    g_SpawnRank.clear();
    g_CharOrder.clear();
    g_CharsScanned = false;
    g_StaticMax = 0;
    g_SpawnedMax = kSpawnedIds;
    g_CharFrames = 0;
    g_CharNext = 0;
}

size_t CharactersKnown()
{
    return g_CharById.size();
}

void CharactersUpdate(const uint8_t* player1, const uint8_t* player2)
{
    if (!g_CharsScanned || g_CharFrames % 30 == 29)
        g_Regions = kernel::GameMemoryRegions();
    if (!g_CharsScanned) {
        g_CharsScanned = true;
        const ULONGLONG start = GetTickCount64();
        std::vector<std::pair<uint32_t, uint8_t*>> all;
        for (uint8_t* o : ScanObjects())
            all.push_back({ IdOf(o), o });
        std::sort(all.begin(), all.end()); // (the spawned ones' ranks: in their order)
        for (const auto& [id, o] : all) {
            if (id & kSpawnedIds)
                g_SpawnedMax = std::max(g_SpawnedMax, id);
            else
                g_StaticMax = std::max(g_StaticMax, id);
            AddCharacter(o, id, player1, player2);
        }
        LOG_INFO("Online: %zu character(s) among %zu objects (%llu ms); the last ids %u, %u", g_CharById.size(),
            all.size(), GetTickCount64() - start, g_StaticMax, g_SpawnedMax);
    }
    if (++g_CharFrames % 30)
        return;
    // every half second: those gone, then the new ones (the ids after the last known: a few thousand lookups)
    for (auto it = g_CharById.begin(); it != g_CharById.end();) {
        if (ObjectById(it->first) != it->second.object) {
            g_CharIdByKey.erase(it->second.key);
            it = g_CharById.erase(it);
        } else {
            ++it;
        }
    }
    g_CharOrder.erase(std::remove_if(g_CharOrder.begin(), g_CharOrder.end(),
                          [](uint32_t id) { return !g_CharById.count(id); }),
        g_CharOrder.end());
    ProbeIds(g_StaticMax + 1, g_StaticMax + 256, g_StaticMax, player1, player2);
    ProbeIds(std::max(kSpawnedIds + 1, g_SpawnedMax > kSpawnedIds + 2048 ? g_SpawnedMax - 2048 : kSpawnedIds + 1),
        g_SpawnedMax + 4096, g_SpawnedMax, player1, player2);
}

int CharactersCapture(uint32_t* keys, uint8_t** objects, int max)
{
    int count = 0;
    const size_t n = g_CharOrder.size();
    size_t k = 0;
    for (; k < n && count < max; ++k) {
        const Character& c = g_CharById[g_CharOrder[(g_CharNext + k) % n]];
        if (ObjectById(c.id) != c.object || !CharacterActive(c.object))
            continue; // (gone since, or a level's template: it plays nothing)
        keys[count] = c.key;
        objects[count] = c.object;
        ++count;
    }
    if (n)
        g_CharNext = (g_CharNext + k) % n;
    return count;
}

std::vector<std::pair<uint32_t, uint8_t*>> CharactersOfClass(uint32_t keyClass)
{
    std::vector<std::pair<uint32_t, uint8_t*>> out;
    for (const auto& [id, c] : g_CharById)
        if ((c.key & 0xFFFF0000u) == keyClass && (c.key & 0x80000000u) && ObjectById(id) == c.object)
            out.push_back({ c.key, c.object });
    return out;
}

std::vector<std::pair<uint32_t, uint8_t*>> SpawnedCharacters()
{
    std::vector<std::pair<uint32_t, uint8_t*>> out;
    for (const auto& [id, c] : g_CharById)
        if ((c.key & 0x80000000u) && ObjectById(id) == c.object && CharacterActive(c.object))
            out.push_back({ c.key, c.object });
    return out;
}

std::vector<uint8_t*> CharacterObjects()
{
    std::vector<uint8_t*> out;
    for (const auto& [id, c] : g_CharById)
        if (ObjectById(id) == c.object && CharacterActive(c.object))
            out.push_back(c.object);
    return out;
}

bool ObjectStill(uint32_t id, const uint8_t* object)
{
    return id && object && ObjectById(id) == object;
}

bool CharacterClassName(uint8_t* character, char (&out)[48])
{
    return ClassNameRaw(character, out);
}

uint32_t CharacterKeyOf(const uint8_t* character)
{
    for (const auto& [id, c] : g_CharById)
        if (c.object == character && ObjectById(id) == c.object)
            return c.key;
    return 0;
}

uint8_t* CharacterByKey(uint32_t key)
{
    const auto k = g_CharIdByKey.find(key);
    if (k == g_CharIdByKey.end())
        return nullptr;
    const auto c = g_CharById.find(k->second);
    if (c == g_CharById.end() || ObjectById(c->first) != c->second.object)
        return nullptr;
    return c->second.object;
}

std::string DescribeCharacters(size_t max)
{
    std::vector<uint32_t> keys;
    for (const auto& [id, c] : g_CharById)
        if (ObjectById(id) == c.object && CharacterActive(c.object))
            keys.push_back(c.key);
    std::sort(keys.begin(), keys.end());
    std::string line;
    for (size_t i = 0; i < keys.size() && i < max; ++i) {
        const Character& c = g_CharById[g_CharIdByKey[keys[i]]];
        char k[16];
        std::snprintf(k, sizeof(k), "%08X ", c.key);
        line += k + DescribeCharacter(c.id, c.object) + "; ";
    }
    return line;
}

std::string ObjectsCommand(const std::string& verb, const std::string& cls, float amount)
{
    const std::vector<uint8_t*> objects = ScanObjects();
    if (verb.empty() || verb == "list") {
        std::map<std::string, int> classes;
        for (uint8_t* o : objects) {
            char name[48];
            if (!ClassNameRaw(o, name))
                continue;
            ++classes[name];
            float m[16];
            if ((cls.empty() || std::strstr(name, cls.c_str())) && ReadMatrix(o, m))
                LOG_INFO("Objects: %08X id %u %s at %.0f %.0f %.0f", uint32_t(uintptr_t(o)), IdOf(o), name, m[12], m[13],
                    m[14]);
        }
        std::string out = std::to_string(objects.size()) + " objects (the log has each):";
        for (const auto& [name, n] : classes)
            out += " " + name + " x" + std::to_string(n);
        LOG_INFO("Objects: %s", out.c_str());
        return out;
    }
    for (uint8_t* o : objects) {
        char name[48];
        if (!ClassNameRaw(o, name) || !std::strstr(name, cls.c_str()))
            continue;
        float m[16];
        if (!ReadMatrix(o, m))
            continue;
        if (verb == "move") {
            m[13] += amount;
            WriteMatrix(o, m);
            LOG_INFO("Objects: %s %u moved up %.0f, now at %.0f %.0f %.0f", name, IdOf(o), amount, m[12], m[13], m[14]);
            return "moved " + std::string(name) + " " + std::to_string(IdOf(o));
        }
        if (verb == "destroy") {
            const uint32_t id = IdOf(o);
            DestroyRaw(o);
            LOG_INFO("Objects: %s %u taken away", name, id);
            return "took away " + std::string(name) + " " + std::to_string(id);
        }
    }
    return "no object of class " + cls;
}

} // namespace swrots::net
