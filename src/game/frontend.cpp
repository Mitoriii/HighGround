// The port's hooks on the front end's screens (see frontend.h).

#include "game/frontend.h"

#include <windows.h>

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "core/log.h"
#include "core/patch.h"
#include "game/customchars.h"
#include "game/custommaps.h"
#include "game/menus.h"
#include "game/release.h"
#include "game/resources.h"
#include "game/roster.h"
#include "input/controls.h"
#include "kernel/kernel.h"

namespace swrots::game {

namespace {

// --- The character select's strip of heads ---------------------------------------------------------------------------
// The select screen (JediList, vtable 0x5D68B8) draws its strip in slot 3 (0x2D56F0): the port's own when the fighters
// do not fit (roster.cpp).
static GAME_VA(kSelectVtable, 0x005D68B8);
constexpr uint32_t kSelectFrameSlot = 3;
static GAME_VA(kSelectFrame, 0x002D56F0);

using FrameFn = void(__fastcall*)(uint8_t*, void*, uint32_t);

void __fastcall SelectFrameHook(uint8_t* screen, void*, uint32_t arg)
{
    if (!DrawSelectStrip(screen, arg))
        reinterpret_cast<FrameFn>(uintptr_t(kSelectFrame))(screen, nullptr, arg);
}

// The Versus arenas (the missionlist's Duel levels): a duel's launch names one of them.
constexpr const char* kDuelArenas[] = { "u103_sep_throneroom_01", "u103_sep_throneroom_02", "u107_uta_grievous_01",
    "u107_uta_grievous_02", "u108_cor_palpatine_01", "u108_cor_palpatine_02", "u110_cor_training_00",
    "u110_cor_training_01", "u110_cor_training_02", "u140_mus_theduel_01", "u140_mus_theduel_02",
    "u150_mus_theduel_01", "u150_mus_theduel_02", "u170_ep4_deathstar_02" };

// --- Custom maps on the arena screen ---------------------------------------------------------------------------------
// The arena list (ArenaList, vtable 0x5D63D8): slot 5 (0x2D2AB0) builds its entries from the mission list's Duel rows
// (+0x5C {cap, count +0x60, data +0x64} of 16-byte entries {TString map, wide text (length first), TString, bool
// unlocked}, added by 0x2D29A0 (thiscall on +0x5C, the entry copied); +0x58 Random's row); the port adds one a custom
// map, the duel's level (u107_uta_grievous_01) with the map's name, after the open arenas and Random: the cursor
// (0x2C69F0) does not move onto a locked row, and the game opens its arenas in order (the locked ones last). A row's
// picture is SmallArenaTextSet[row] (0x2D2460: item +0x3C, set while it draws; a custom row's place in the set is
// swapped in for that draw), the large one LargeArenaTextSet[...] (0x2D2500, slot 0x8C: the cursor +0x20, the picture
// item +0x40, its record +0x1C), which the port points at its place for a custom row (PatchArenaScreen adds them
// after the game's); their pictures are the map's own (mods\maps\<id>\arena_small.stx 128x32, arena_large.stx 256x128) when
// it has them. Chosen (slot 0x88, 0x2D21A0), a custom row makes the duel's launch the dev map's duel on that map
// (VersusLaunch).
static GAME_VA(kArenaVtable, 0x005D63D8);
constexpr uint32_t kArenaBuildSlot = 0x14, kArenaChosenSlot = 0x88, kArenaCursorSlot = 0x8C, kArenaRowSlot = 0x7C;
static GAME_VA(kArenaBuild, 0x002D2AB0);
static GAME_VA(kArenaChosen, 0x002D21A0);
static GAME_VA(kArenaCursor, 0x002D2500);
static GAME_VA(kArenaRow, 0x002D2460);
static GAME_VA(kLaunchSettings, 0x007F33FC); // -> the launch settings; +0x80 the arena screen's remembered cursor
static GAME_VA(kArenaAdd, 0x002D29A0);
static GAME_VA(kStringInit, 0x00225100);
static GAME_VA(kStringAssign, 0x00225A10);
static GAME_VA(kStringFree, 0x00225230);
constexpr const char* kArenaLevel = "u107_uta_grievous_01";
int g_FirstCustomRow = -1; // the arena list's first custom map's row, -1 none
int g_VersusMap = 0;

std::wstring Wide(const std::string& text) // UTF-8 (maps' names can have accents)
{
    if (text.empty())
        return {};
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), int(text.size()), nullptr, 0);
    if (length <= 0)
        return std::wstring(text.begin(), text.end());
    std::wstring wide(size_t(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), wide.data(), length);
    return wide;
}

using ArenaFn = void(__fastcall*)(uint8_t*, void*);
using ArenaRowFn = void(__fastcall*)(uint8_t*, void*, uint32_t, float, int);

std::string MapPicture(const CustomMap& map, const char* name)
{
    const std::string file = "maps\\" + map.id + "\\" + name;
    return ModFileExists(file + ".stx") ? file : std::string();
}

uint8_t* g_ArenaList = nullptr; // the arena list last built (the arena screen's, while it is up)

// The custom maps' rows, added to the list the game built.
void AddCustomRows(uint8_t* list)
{
    const std::vector<const CustomMap*> maps = VersusMaps();
    if (maps.empty())
        return;
    // their rows: before the first locked one (Random's comes before it too), else last
    const int before = *reinterpret_cast<int*>(list + 0x60);
    int at = before;
    for (int i = 0; i < before; ++i)
        if (!(*reinterpret_cast<uint8_t**>(list + 0x64))[i * 16 + 0xC]) {
            at = i;
            break;
        }
    for (size_t i = 0; i < maps.size(); ++i) {
        const std::string id = "IDS_PORT_ARENA_" + std::to_string(i);
        SetMenuText(id.c_str(), Wide(maps[i]->name));
        struct {
            uint32_t map;
            const wchar_t* text;
            uint32_t spare;
            uint8_t unlocked, pad[3];
        } entry = {};
        reinterpret_cast<void(__fastcall*)(uint32_t*, void*)>(uintptr_t(kStringInit))(&entry.map, nullptr);
        reinterpret_cast<void(__fastcall*)(uint32_t*, void*)>(uintptr_t(kStringInit))(&entry.spare, nullptr);
        reinterpret_cast<void(__fastcall*)(uint32_t*, void*, const char*)>(uintptr_t(kStringAssign))(&entry.map, nullptr,
            kArenaLevel);
        entry.text = MenuTextBuffer(id.c_str());
        entry.unlocked = 1;
        reinterpret_cast<void(__fastcall*)(uint8_t*, void*, const void*)>(uintptr_t(kArenaAdd))(list + 0x5C, nullptr, &entry);
        reinterpret_cast<void(__fastcall*)(uint32_t*, void*)>(uintptr_t(kStringFree))(&entry.map, nullptr);
        reinterpret_cast<void(__fastcall*)(uint32_t*, void*)>(uintptr_t(kStringFree))(&entry.spare, nullptr);
    }
    // appended; moved to their place (the entries are plain 16 bytes: their strings are pooled pointers)
    const int count = *reinterpret_cast<int*>(list + 0x60), added = count - before;
    uint8_t* entries = *reinterpret_cast<uint8_t**>(list + 0x64);
    if (added > 0 && at < before) {
        std::vector<uint8_t> moved(entries + before * 16, entries + count * 16);
        std::memmove(entries + (at + added) * 16, entries + at * 16, size_t(before - at) * 16);
        std::memcpy(entries + at * 16, moved.data(), moved.size());
        int& random = *reinterpret_cast<int*>(list + 0x58);
        if (random != 100 && random >= at)
            random += added;
    }
    g_FirstCustomRow = at;
    LOG_INFO("Front end: %d custom map(s) on the arena screen from row %d", added, g_FirstCustomRow);
}

// The custom map of an arena row, or null.
const CustomMap* RowMap(int row)
{
    const std::vector<const CustomMap*> maps = VersusMaps();
    const int k = g_FirstCustomRow < 0 ? -1 : row - g_FirstCustomRow;
    return k >= 0 && k < int(maps.size()) ? maps[size_t(k)] : nullptr;
}

uint8_t* SetRecord(uint8_t* item, int index)
{
    uint8_t* data = item ? *reinterpret_cast<uint8_t**>(item + 8) : nullptr;
    uint8_t* set = data ? *reinterpret_cast<uint8_t**>(data + 0x2C) : nullptr;
    if (!set || index >= *reinterpret_cast<int*>(set + 8))
        return nullptr;
    return (*reinterpret_cast<uint8_t***>(set + 0xC))[index];
}

void __fastcall ArenaCursorHook(uint8_t* list, void*)
{
    reinterpret_cast<ArenaFn>(uintptr_t(kArenaCursor))(list, nullptr);
    const int row = *reinterpret_cast<int*>(list + 0x20);
    const CustomMap* map = RowMap(row);
    uint8_t* item = *reinterpret_cast<uint8_t**>(list + 0x40);
    if (!map || !item)
        return;
    uint8_t* record = SetRecord(item, 16 + (row - g_FirstCustomRow)); // after the game's 16 (locked, 14, Random)
    if (!record)
        return;
    *reinterpret_cast<uint8_t**>(item + 0x1C) = record;
    const std::string picture = MapPicture(*map, "arena_large");
    if (!picture.empty())
        DrawRecordWith(record, picture);
}

void __fastcall ArenaBuildHook(uint8_t* list, void*)
{
    g_ArenaList = list;
    // The game's build ends by reading the remembered cursor's row (0x2D2500). After a duel on a custom map that is a
    // row added only below, past the entries' end (a crash when nothing is mapped there): it builds with the first
    // row, and the cursor is put back once every row is there.
    g_FirstCustomRow = -1;
    uint8_t* launch = *reinterpret_cast<uint8_t**>(uintptr_t(kLaunchSettings));
    int* remembered = launch ? reinterpret_cast<int*>(launch + 0x80) : nullptr;
    const int row = remembered ? *remembered : 0;
    if (remembered)
        *remembered = 0;
    reinterpret_cast<ArenaFn>(uintptr_t(kArenaBuild))(list, nullptr);
    if (remembered)
        *remembered = row;
    AddCustomRows(list);
    // (it may name a row of another start's list)
    if (row > 0 && row < *reinterpret_cast<int*>(list + 0x60)) {
        *reinterpret_cast<int*>(list + 0x20) = row;
        ArenaCursorHook(list, nullptr);
    }
}

void __fastcall ArenaRowHook(uint8_t* list, void*, uint32_t context, float x, int row)
{
    const CustomMap* map = RowMap(row);
    uint8_t* item = *reinterpret_cast<uint8_t**>(list + 0x3C);
    uint8_t* data = item ? *reinterpret_cast<uint8_t**>(item + 8) : nullptr;
    uint8_t* set = data ? *reinterpret_cast<uint8_t**>(data + 0x2C) : nullptr;
    const int place = 15 + (row - g_FirstCustomRow); // after the game's 15 (14 arenas, Random)
    if (!map || !set || row >= *reinterpret_cast<int*>(set + 8) || place >= *reinterpret_cast<int*>(set + 8)) {
        reinterpret_cast<ArenaRowFn>(uintptr_t(kArenaRow))(list, nullptr, context, x, row);
        return;
    }
    // the row's draw takes the set's entry of its row: the custom map's place stands there for it
    uint8_t** records = *reinterpret_cast<uint8_t***>(set + 0xC);
    std::swap(records[row], records[place]);
    const std::string picture = MapPicture(*map, "arena_small");
    if (!picture.empty())
        DrawRecordWith(records[row], picture);
    reinterpret_cast<ArenaRowFn>(uintptr_t(kArenaRow))(list, nullptr, context, x, row);
    std::swap(records[row], records[place]);
}

void __fastcall ArenaChosenHook(uint8_t* list, void*)
{
    const CustomMap* map = RowMap(*reinterpret_cast<int*>(list + 0x20));
    g_VersusMap = 0;
    if (map)
        for (size_t i = 0; i < CustomMaps().size(); ++i)
            if (&CustomMaps()[i] == map)
                g_VersusMap = int(i) + 1;
    reinterpret_cast<ArenaFn>(uintptr_t(kArenaChosen))(list, nullptr);
}

const CustomMap* VersusMap()
{
    const auto& maps = CustomMaps();
    return g_VersusMap > 0 && g_VersusMap <= int(maps.size()) ? &maps[size_t(g_VersusMap - 1)] : nullptr;
}

// The game's launch of a Versus duel (map: one of its arenas) with a custom map chosen: the dev map's duel on it.
void VersusLaunch(std::string& arguments)
{
    const CustomMap* map = VersusMap();
    if (!map)
        return;
    std::string words = " " + arguments + " ";
    std::string lower = words;
    for (char& c : lower)
        c = char(tolower(static_cast<unsigned char>(c)));
    for (const char* arena : kDuelArenas) {
        const std::string token = std::string(" map:") + arena + " ";
        const size_t at = lower.find(token);
        if (at == std::string::npos)
            continue;
        words.replace(at, token.size(), " map:u107_uta_grievous_01 ");
        arguments = words.substr(1, words.size() - 2) + " devmap:1 versus:1 custommap:" + map->id;
        LOG_INFO("Versus: the duel on %s", map->name.c_str());
        return;
    }
}

// --- Screen changes (for scripted menu tests' screen marks) ---------------------------------------------------------
// The front end changes screens through its transition object (0x2D1B80, thiscall (const TString* name): the name's
// pooled text is latched) and switches a screen's children (0xD4070, thiscall (const key*): the name's hash).
static GAME_VA(kTransition, 0x002D1B80);
constexpr uint8_t kTransitionBytes[] = { 0x33, 0xC0, 0x56, 0x8B, 0x74, 0x24, 0x08 }; // xor eax, eax; push esi; mov esi, [esp+8]
static GAME_VA(kChildSwitch, 0x000D4070);
constexpr uint8_t kChildSwitchBytes[] = { 0x56, 0x8B, 0xF1, 0x8B, 0x46, 0x2C }; // push esi; mov esi, ecx; mov eax, [esi+0x2C]
using ScreenFn = uint32_t(__fastcall*)(void*, void*, const uint32_t*);
ScreenFn g_Transition = nullptr, g_ChildSwitch = nullptr;

// A mark names the screen (its key is the name's hash), or gives the key itself ("0x..."): the transition's names are
// not always the screens' (the Versus row's select screen is 0x8DC51DC9).
bool ScreenMatches(const char* name, uint32_t key)
{
    if (name[0] == '0' && (name[1] == 'x' || name[1] == 'X'))
        return std::strtoul(name, nullptr, 16) == key;
    return MenuKey(name) == key;
}

uint32_t g_LastScreen = 0; // the screen the front end last switched to (LastShellScreen)

uint32_t __fastcall TransitionHook(void* self, void*, const uint32_t* name)
{
    if (name) {
        g_LastScreen = *name;
        LOG_DEBUG("Menus: screen 0x%08X", *name);
        input::NoteMenuScreen(&ScreenMatches, *name);
    }
    return g_Transition(self, nullptr, name);
}

uint32_t g_LastChild = 0; // the child screen the front end last switched to (LastShellChildScreen)

uint32_t __fastcall ChildSwitchHook(void* self, void*, const uint32_t* key)
{
    if (key) {
        g_LastChild = *key;
        LOG_DEBUG("Menus: child screen 0x%08X", *key);
        input::NoteMenuScreen(&ScreenMatches, *key);
    }
    return g_ChildSwitch(self, nullptr, key);
}

uint8_t* Trampoline(uint32_t address, uint32_t length)
{
    uint8_t* stub = AllocStub(length + 5);
    std::memcpy(stub, reinterpret_cast<const void*>(uintptr_t(address)), length); // the running release's own bytes
    stub[length] = 0xE9;
    const int32_t back = int32_t(address + length) - int32_t(uintptr_t(stub) + length + 5);
    std::memcpy(stub + length + 1, &back, 4);
    return stub;
}

} // namespace

uint32_t LastShellScreen()
{
    return g_LastScreen;
}

uint32_t LastShellChildScreen()
{
    return g_LastChild;
}

bool ArenaCursorToRandom()
{
    if (!g_ArenaList || g_LastScreen != MenuKey("select_arena")) {
        LOG_INFO("Online: no arena list to pick from (list %p, screen 0x%08X)", static_cast<void*>(g_ArenaList), g_LastScreen);
        return false;
    }
    __try {
        // one of the open arenas (each entry 16 bytes, +0xC its unlocked byte), at random
        const int count = *reinterpret_cast<int*>(g_ArenaList + 0x60);
        const uint8_t* entries = *reinterpret_cast<uint8_t**>(g_ArenaList + 0x64);
        int open[64], n = 0;
        for (int i = 0; i < count && n < 64; ++i)
            if (entries[i * 16 + 0xC])
                open[n++] = i;
        if (!n)
            return false;
        *reinterpret_cast<int*>(g_ArenaList + 0x20) = open[GetTickCount() % unsigned(n)];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void InstallFrontEnd()
{
    g_LastScreen = 0;
    g_LastChild = 0;
    g_ArenaList = nullptr;
    // made again at every start (ResetStubsForBoot), as the jumps into every new image
    uint8_t* transition = Trampoline(kTransition, sizeof kTransitionBytes);
    uint8_t* childSwitch = Trampoline(kChildSwitch, sizeof kChildSwitchBytes);
    if (MatchesCode(kTransition, kTransitionBytes, sizeof kTransitionBytes) &&
        MatchesCode(kChildSwitch, kChildSwitchBytes, sizeof kChildSwitchBytes)) {
        g_Transition = reinterpret_cast<ScreenFn>(transition);
        g_ChildSwitch = reinterpret_cast<ScreenFn>(childSwitch);
        PatchHook(kTransition, reinterpret_cast<const void*>(&TransitionHook));
        PatchHook(kChildSwitch, reinterpret_cast<const void*>(&ChildSwitchHook));
    }
    const uint32_t frameSlot = kSelectVtable + kSelectFrameSlot * 4;
    if (*reinterpret_cast<const uint32_t*>(uintptr_t(frameSlot)) != kSelectFrame) {
        LOG_WARN("Front end: the menus' code is not as expected; no custom maps in them");
        return;
    }
    const uint32_t frame = uint32_t(reinterpret_cast<uintptr_t>(&SelectFrameHook));
    PatchBytes(frameSlot, &frame, 4);
    const auto slotIs = [](uint32_t slot, uint32_t function) {
        return *reinterpret_cast<const uint32_t*>(uintptr_t(kArenaVtable + slot)) == function;
    };
    if (slotIs(kArenaBuildSlot, kArenaBuild) && slotIs(kArenaChosenSlot, kArenaChosen) &&
        slotIs(kArenaCursorSlot, kArenaCursor) && slotIs(kArenaRowSlot, kArenaRow)) {
        const auto patch = [](uint32_t slot, const void* hook) {
            const uint32_t value = uint32_t(reinterpret_cast<uintptr_t>(hook));
            PatchBytes(kArenaVtable + slot, &value, 4);
        };
        patch(kArenaBuildSlot, reinterpret_cast<const void*>(&ArenaBuildHook));
        patch(kArenaChosenSlot, reinterpret_cast<const void*>(&ArenaChosenHook));
        patch(kArenaCursorSlot, reinterpret_cast<const void*>(&ArenaCursorHook));
        patch(kArenaRowSlot, reinterpret_cast<const void*>(&ArenaRowHook));
    } else {
        LOG_WARN("Front end: the arena screen's code is not as expected; no custom maps on it");
    }
    kernel::SetLaunchFilter(&VersusLaunch);
}

} // namespace swrots::game
