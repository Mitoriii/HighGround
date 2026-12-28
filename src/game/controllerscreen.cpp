// The Controller screen's PlayStation controller (see controllerscreen.h).
//
// The screen (interfc\front_end\xml\controller.xml in the main menu, interfc\pause_controller.xml in a level) has both
// consoles' controllers: two items, "xbox" (handler XBoxConfig) and "ps2" (PS2Config), whose children are the pictures
// (ControllerTexture) and the labels (ControllerText). A child draws only while its parent's handler is shown (+0x19),
// and the Xbox executable's PS2Config hides itself as it is set up (slot 0, 0x2602E0). The port shows the one that fits
// the button prompts, looked at each time a child draws, so it follows the controller in use.
//
// The labels' texts depend on the configuration (A-D) that has the focus: ControllerScreenButton's slot 5 has
// XBoxConfig write them (0x2C11C0, thiscall (configuration)), through eight label handlers it holds at +0x38. The
// PlayStation 2 version of that function is not in this executable; the same one is called with the "ps2" item's labels
// in those places, each button at its place on a PlayStation controller (as in input/playstation.cpp).
//
// With the keyboard and mouse it is a list instead: the "ps2" item's labels moved into two columns, each after the cap
// of the key that presses its button (prompts.h, DrawKeyCap), and Force Heal's in a label the game leaves empty.
//
// The main menu has the PlayStation 2 pictures (interfc\front_end\s_ctrl_controller_ps2, s_ctrl_ps2_l1...). The levels
// do not: the port draws copies of the main menu's in their place (interfc\port_controller), the controller's half the
// height, as the PlayStation 2 version's own in a level (256 x 128).
//
// A handler: +4 its place, +8 its item, +0x19 whether it is shown; a label keeps its parent's handler at +0x7C, a
// picture at +0x38. An item: +0x24 its screen, +0x80 its handler, +0x84 its number (a configuration's), +0x5C and
// +0x5E its position (32 to a unit), +0xE4 and +0xE6 where its text draws.

#include "game/controllerscreen.h"

#include <windows.h>

#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

#include "core/log.h"
#include "core/patch.h"
#include "game/characters.h"
#include "game/menus.h"
#include "game/prompts.h"
#include "game/release.h"
#include "game/resources.h"
#include "input/controls.h"

namespace swrots::game {

namespace {

static GAME_VA(kPs2ConfigVtable, 0x005D2A50);
static GAME_VA(kXboxConfigVtable, 0x005D2BB8);
static GAME_VA(kTextureVtable, 0x005D2AE8);
static GAME_VA(kTextureDraw, 0x002C2120);
static GAME_VA(kTextVtable, 0x005D2C10);
static GAME_VA(kTextDraw, 0x002C1B90);
static GAME_VA(kButtonVtable, 0x005D2B40);
static GAME_VA(kButtonFocus, 0x002C23A0);
static GAME_VA(kWriteLabels, 0x002C11C0); // thiscall XBoxConfig (configuration)
static GAME_VA(kScreenItem, 0x000D40C0);  // thiscall screen (name) -> the item or null
static GAME_VA(kSetText, 0x002C4A00);     // thiscall label (text, its length first)
static GAME_VA(kEngine, 0x00645F7C);
static GAME_VA(kItemChild, 0x000DC530);   // thiscall item (name) -> the child

constexpr int kDrawSlot = 3, kFocusSlot = 5;
constexpr uint32_t kTexturePicture = 0x1C, kPlacePosition = 0x58; // null without one; x, y (32 to a unit)
constexpr uint32_t kHandlerPlace = 0x04, kHandlerItem = 0x08, kHandlerShown = 0x19, kTextureParent = 0x38, kTextParent = 0x7C;
constexpr uint32_t kTextLines = 0x6C; // a label's number of lines (a byte)
constexpr uint32_t kItemKey = 0x04, kItemScreen = 0x24, kItemX = 0x5C, kItemY = 0x5E, kItemHandler = 0x80, kItemNumber = 0x84,
    kItemDrawX = 0xE4, kItemDrawY = 0xE6; // where a label draws, on the screen
constexpr float kPositionUnit = 32.0f;

// XBoxConfig's labels from +0x38 on (A, B, X, Y, White, Black, L, R), as the "ps2" item names them.
constexpr uint32_t kLabels = 0x38;
constexpr const char* kPs2Labels[] = { "X", "circle", "square", "triangle", "L1", "R1", "L2", "R2" };

constexpr const char* kLevelPictures = "interfc\\port_controller\\"; // pad, l1, l2, r1, r2
constexpr const char* kMenuPicture = "interfc\\front_end\\s_ctrl_controller_ps2.stx";

template <typename T> T& At(uint8_t* object, uint32_t offset) { return *reinterpret_cast<T*>(object + offset); }

using FindFn = uint8_t*(__fastcall*)(uint8_t*, void*, const char*);

// The keyboard's list: each key's cap, then what it does. The labels are the "ps2" item's, each put in its row as it
// draws; a key does what the controller's button it presses does, so its label is that button's.
struct KeyRow {
    const char* label; // the "ps2" item's child
    int column, row;
    std::initializer_list<const wchar_t*> actions; // as in controls.ini (DrawKeyCap)
};
const KeyRow kKeyRows[] = {
    { "move", 0, 0, { L"MoveForward", L"MoveLeft", L"MoveBack", L"MoveRight" } },
    { "X", 0, 1, { L"Jump" } },
    { "square", 0, 2, { L"FastAttack" } },
    { "triangle", 0, 3, { L"StrongAttack" } },
    { "circle", 0, 4, { L"CriticalAttack" } },
    { "pause", 0, 5, { L"Pause" } },
    { "force", 1, 0, { L"ForceTargetUp", L"ForceTargetLeft", L"ForceTargetDown", L"ForceTargetRight" } },
    { "R2", 1, 1, { L"PushGrasp" } },
    { "R1", 1, 2, { L"StunLightning" } },
    { "target", 1, 3, { L"ForceHeal" } },
    { "L1", 1, 4, { L"SaberThrow" } },
    { "L2", 1, 5, { L"Block" } },
};
constexpr const char* kHealLabel = "target"; // a label the game leaves empty
constexpr float kKeyRight[] = { 78.0f, 250.0f }, kLabelGap = 6.0f; // from the "xbox" item: the caps' right edge
constexpr float kRowTop = -4.0f, kRowStep = 33.0f, // the first row's top from the first configuration's
    kCapHeight = 32.0f, kLineHeight = 12.0f;

const KeyRow* RowOf(uint8_t* item)
{
    static uint32_t keys[std::size(kKeyRows)] = {};
    for (size_t i = 0; i < std::size(kKeyRows); ++i) {
        if (!keys[i])
            keys[i] = MenuKey(kKeyRows[i].label);
        if (keys[i] == At<uint32_t>(item, kItemKey))
            return &kKeyRows[i];
    }
    return nullptr;
}

void DrawKeyRow(uint8_t* self, uint8_t* parent, void* colours)
{
    uint8_t* item = At<uint8_t*>(self, kHandlerItem);
    uint8_t* ps2 = At<uint8_t*>(parent, kHandlerItem);
    uint8_t* screen = ps2 ? At<uint8_t*>(ps2, kItemScreen) : nullptr;
    uint8_t* xbox = screen ? reinterpret_cast<FindFn>(uintptr_t(kScreenItem))(screen, nullptr, "xbox") : nullptr;
    uint8_t* first = screen ? reinterpret_cast<FindFn>(uintptr_t(kScreenItem))(screen, nullptr, "configA") : nullptr;
    const KeyRow* row = item && xbox && first ? RowOf(item) : nullptr;
    if (!row)
        return;
    const auto place = [](uint8_t* of, uint32_t at) { return float(At<int16_t>(of, at)) / kPositionUnit; };
    const float right = place(xbox, kItemX) + kKeyRight[row->column];
    const float top = place(first, kItemY) + kRowTop + float(row->row) * kRowStep;
    if (!DrawKeyCap(row->actions, right, top, kCapHeight, *static_cast<const float*>(colours)))
        return; // no key does it
    // the label beside the cap, its lines around the cap's middle
    const float lines = float(self[kTextLines]);
    int16_t& x = At<int16_t>(item, kItemDrawX);
    int16_t& y = At<int16_t>(item, kItemDrawY);
    const int16_t ownX = x, ownY = y;
    x = int16_t((right + kLabelGap) * kPositionUnit);
    y = int16_t((top + (kCapHeight - lines * kLineHeight) / 2) * kPositionUnit);
    reinterpret_cast<void(__fastcall*)(uint8_t*, void*, void*)>(uintptr_t(kTextDraw))(self, nullptr, colours);
    x = ownX;
    y = ownY;
}

// A level's PlayStation picture: the screen has none (the level's files do not have it), so the port's own is loaded
// and drawn in its place.
struct LevelPicture {
    const char* item; // the "ps2" item's child
    const char* file; // in kLevelPictures
    float w, h;
    uint32_t key;
    void* handle;
    bool tried;
};
LevelPicture g_LevelPictures[] = {
    { "ps2icon", "pad", 256, 128 }, { "ps2L1icon", "l1", 32, 32 }, { "ps2L2icon", "l2", 32, 32 },
    { "ps2R1icon", "r1", 32, 32 }, { "ps2R2icon", "r2", 32, 32 },
};

// Whether a picture item has its picture (its picture set at +0x1C, the picture at +0xC of it).
bool HasPicture(uint8_t* self)
{
    uint8_t* set = At<uint8_t*>(self, kTexturePicture);
    return set && At<void*>(set, 0xC);
}

void DrawLevelPicture(uint8_t* self, void* colours)
{
    uint8_t* item = At<uint8_t*>(self, kHandlerItem);
    const uint8_t* at = At<uint8_t*>(self, kHandlerPlace);
    for (LevelPicture& picture : g_LevelPictures) {
        if (!picture.key)
            picture.key = MenuKey(picture.item);
        if (!item || !at || At<uint32_t>(item, kItemKey) != picture.key)
            continue;
        if (!picture.tried) {
            picture.tried = true;
            const std::string file = std::string(kLevelPictures) + picture.file;
            if (MakeGeneratedResource(file + ".stx"))
                picture.handle = LoadPictureFile(file.c_str());
            if (!picture.handle)
                LOG_WARN("Controller screen: %s did not load", picture.file);
        }
        const auto* place = reinterpret_cast<const int16_t*>(at + kPlacePosition);
        DrawMenuPicture(picture.handle, float(place[0]) / kPositionUnit, float(place[1]) / kPositionUnit, picture.w,
            picture.h, *static_cast<const float*>(colours));
        return;
    }
}

// Draws a picture or a label with its parent shown or hidden as the controller in use asks.
void DrawChild(uint8_t* self, uint32_t parentAt, uint32_t draw, void* colours)
{
    const auto original = reinterpret_cast<void(__fastcall*)(uint8_t*, void*, void*)>(uintptr_t(draw));
    uint8_t* parent = At<uint8_t*>(self, parentAt);
    const uint32_t vtable = parent ? At<uint32_t>(parent, 0) : 0;
    if (vtable != kPs2ConfigVtable && vtable != kXboxConfigVtable) {
        original(self, nullptr, colours);
        return;
    }
    const bool ps2 = vtable == kPs2ConfigVtable, keyboard = input::KeyboardPrompts();
    const uint8_t shown = parent[kHandlerShown];
    if (ps2)
        parent[kHandlerShown] = keyboard || input::PlayStationPrompts();
    else if (keyboard || input::PlayStationPrompts())
        parent[kHandlerShown] = 0;
    if (!keyboard) {
        uint8_t* item = At<uint8_t*>(self, kHandlerItem);
        if (ps2 && parentAt == kTextureParent && input::PlayStationPrompts() && !HasPicture(self))
            DrawLevelPicture(self, colours);
        else if (!ps2 || !item || At<uint32_t>(item, kItemKey) != MenuKey(kHealLabel))
            original(self, nullptr, colours);
    } else if (ps2 && parentAt == kTextParent) {
        DrawKeyRow(self, parent, colours);
    }
    parent[kHandlerShown] = shown;
}

void __fastcall TextureDraw(uint8_t* self, void*, void* colours) { DrawChild(self, kTextureParent, kTextureDraw, colours); }
void __fastcall TextDraw(uint8_t* self, void*, void* colours) { DrawChild(self, kTextParent, kTextDraw, colours); }

// A configuration gets the focus: its labels, on the PlayStation controller too.
void __fastcall ButtonFocus(uint8_t* self, void*)
{
    reinterpret_cast<void(__fastcall*)(uint8_t*, void*)>(uintptr_t(kButtonFocus))(self, nullptr);
    uint8_t* item = At<uint8_t*>(self, kHandlerItem);
    uint8_t* screen = item ? At<uint8_t*>(item, kItemScreen) : nullptr;
    uint8_t* ps2 = screen ? reinterpret_cast<FindFn>(uintptr_t(kScreenItem))(screen, nullptr, "ps2") : nullptr;
    if (!ps2)
        return;
    alignas(4) uint8_t config[0x58] = {}; // stands in for XBoxConfig: only its labels are read
    for (uint32_t i = 0; i < std::size(kPs2Labels); ++i) {
        uint8_t* label = reinterpret_cast<FindFn>(uintptr_t(kItemChild))(ps2, nullptr, kPs2Labels[i]);
        uint8_t* handler = label ? At<uint8_t*>(label, kItemHandler) : nullptr;
        if (!handler)
            return;
        At<uint8_t*>(config, kLabels + i * 4) = handler;
    }
    reinterpret_cast<void(__fastcall*)(uint8_t*, void*, int)>(uintptr_t(kWriteLabels))(config, nullptr, At<int>(item, kItemNumber));

    // the keyboard's key for Force Heal (a controller's: both sticks clicked, which no label has)
    uint8_t* heal = reinterpret_cast<FindFn>(uintptr_t(kItemChild))(ps2, nullptr, kHealLabel);
    uint8_t* handler = heal ? At<uint8_t*>(heal, kItemHandler) : nullptr;
    uint8_t* engine = *reinterpret_cast<uint8_t**>(uintptr_t(kEngine));
    uint8_t* texts = At<uint8_t*>(At<uint8_t*>(engine, 0x38), 0x94);
    const uint32_t key = MenuKey("IDS_SHELL_FORCE_HEAL");
    uint32_t out[4] = {};
    const uint32_t* text = reinterpret_cast<const uint32_t*(__fastcall*)(uint8_t*, void*, uint32_t*, const uint32_t*, int)>(
        uintptr_t(At<uint32_t*>(texts, 0)[1]))(texts, nullptr, out, &key, 0);
    if (handler && text && *text)
        reinterpret_cast<void(__fastcall*)(uint8_t*, void*, uint32_t)>(uintptr_t(kSetText))(handler, nullptr, *text);
}

// The pictures a level lacks, under names of the port's own (a loose file named as one of the main menu's would be
// read there in its place, which the main menu's loading does not stand). The controller's scale and place were
// measured on the PlayStation 2 version's own.
bool MakePicture(const std::string& lowerName, std::vector<uint8_t>& data)
{
    const std::string folder = kLevelPictures;
    if (lowerName.compare(0, folder.size(), folder) != 0)
        return false;
    const std::string name = lowerName.substr(folder.size());
    if (name == "pad.stx")
        return MakeScaledPicture(kMenuPicture, "port_controller_pad", 256, 128, 0.77f, 30.0f, -34.5f, data);
    for (const char* button : { "l1", "l2", "r1", "r2" })
        if (name == std::string(button) + ".stx")
            return MakeScaledPicture(std::string("interfc\\front_end\\s_ctrl_ps2_") + button + ".stx",
                std::string("port_controller_") + button, 32, 32, 1.0f, 0.0f, 0.0f, data);
    return false;
}

} // namespace

void InstallControllerScreen()
{
    const auto slot = [](uint32_t vtable, int i) { return vtable + uint32_t(i) * 4; };
    const auto holds = [&](uint32_t vtable, int i, uint32_t function) {
        return *reinterpret_cast<const uint32_t*>(uintptr_t(slot(vtable, i))) == function;
    };
    if (!holds(kTextureVtable, kDrawSlot, kTextureDraw) || !holds(kTextVtable, kDrawSlot, kTextDraw) ||
        !holds(kButtonVtable, kFocusSlot, kButtonFocus)) {
        LOG_WARN("Controller screen: the game's code is not as expected; it stays the Xbox controller's");
        return;
    }
    const auto patch = [&](uint32_t vtable, int i, const void* hook) {
        const uint32_t value = uint32_t(reinterpret_cast<uintptr_t>(hook));
        PatchBytes(slot(vtable, i), &value, 4);
    };
    patch(kTextureVtable, kDrawSlot, reinterpret_cast<const void*>(&TextureDraw));
    patch(kTextVtable, kDrawSlot, reinterpret_cast<const void*>(&TextDraw));
    patch(kButtonVtable, kFocusSlot, reinterpret_cast<const void*>(&ButtonFocus));
    for (LevelPicture& picture : g_LevelPictures) { // this start's
        picture.handle = nullptr;
        picture.tried = false;
    }
    RegisterResourceGenerator(&MakePicture);
}

} // namespace swrots::game
