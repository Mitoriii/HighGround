// The Characters screen (see charscreen.h).
//
// The in-game menus' screens are listed in gameinfo\guilist.txt (guilist_noturret.txt in two levels); the HUD loads
// each (0xD5270, a type-31 resource) into its list (+0x1F4 its count, +0x1F8 the screens; +0x1FC the current one). The
// port adds a line, declares the resource to the level then and serves it from memory, made from
// interfc\pause_settings.xml: its header, veils, title, highlight, prompts and texture sets, with rows of its own.
//
// The compiled screen (read by 0xD4BE0): a u32, the screen's name, its first item's name, its number of top-level items,
// the items, then two more lists, each a u32 count and its entries: one that is empty in Settings, and the texture
// sets. An item ends with its number of children, the children, then the number of its own pictures and the pictures.
//
// The rows are Navigation handlers (vtable 0x5CFB80) with a draw and events of the port's: the text as the game's rows
// draw theirs (0xA7640 with the menu font; the focused row in the menus' focus colour). The game's menus get no input
// while the screen is up (the Characters menu holds player 1's), so the rows' links are not followed: the focus is moved
// with the game's own function (0xD4070).

#include "game/charscreen.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <sstream>
#include <vector>

#include "core/log.h"
#include "game/menus.h"
#include "game/release.h"
#include "game/resources.h"

namespace swrots::game {

namespace {

constexpr const char* kScreenName = "pause_characters";
constexpr const char* kScreenFile = "interfc\\pause_characters.xml";
constexpr const char* kSourceFile = "interfc\\pause_settings.xml";
constexpr const char* kScreenLists[] = { "gameinfo\\guilist.txt", "gameinfo\\guilist_noturret.txt" };
constexpr int kScreenType = 31;
constexpr const char* kRowAction = "PortCharactersRow";
constexpr const char* kStatusName = "characters_status";

static GAME_VA(kHudObject, 0x007F03B4);
static GAME_VA(kNavigationVtable, 0x005CFB80);
static GAME_VA(kNavigationDraw, 0x002B1D10);
static GAME_VA(kNavigationEvent, 0x002B3CA0);
static GAME_VA(kMakeNavigation, 0x002B24D0);
static GAME_VA(kDrawMenuText, 0x000A7640);  // cdecl (font, x, y, text, colour*, scale x, scale y)
static GAME_VA(kFocusItem, 0x000D4070);     // thiscall screen (key*)
static GAME_VA(kOpenPause, 0x002A73E0);     // thiscall HUD (player)
static GAME_VA(kResumeGame, 0x002A8150);    // thiscall HUD ()
static GAME_VA(kBlurOn, 0x000A1DF0);        // cdecl ()
static GAME_VA(kBlurOff, 0x000A1E10);       // cdecl ()
static GAME_VA(kBlurAmount, 0x000A1E30);    // cdecl (float)

constexpr uint32_t kObjectFlags = 0x0C, kObjectReady = 0x40000;
constexpr uint32_t kHudScreenCount = 0x1F4, kHudScreens = 0x1F8, kHudCurrent = 0x1FC, kHudPauseUp = 0x2B8, kHudBusy = 0x51C;
constexpr uint32_t kHudEventSlot = 0x280, kHudSoundSlot = 0x2DC;
constexpr uint32_t kScreenKey = 0x38;
constexpr uint32_t kHandlerPlace = 0x04, kHandlerItem = 0x08, kHandlerFocused = 0x18, kHandlerShown = 0x19;
constexpr uint32_t kPlaceX = 0x58, kPlaceY = 0x5A, kItemKey = 0x04;
constexpr float kPositionUnit = 32.0f;
constexpr int kEventBack = 0x26;
constexpr int kNavigationSlots = 27, kDrawSlot = 3, kEventSlot = 4, kMakeSlot = 10;

// --- The layout (the menus' 640x480) ------------------------------------------------------------------------------
// Settings' panel grown by 48 at the top and at the bottom for the rows; its dark panel stops short of the right, where
// the previewed character stands, and its whole-screen veil is left out.
constexpr float kGrow = 48.0f, kRowStep = 24.0f;
constexpr float kPanelTop = 96.0f - kGrow, kPanelBottom = 384.0f + kGrow, kPanelRight = 430.0f;
constexpr float kRowsTop = 147.0f - kGrow, kVeilsTop = 149.0f - kGrow;
constexpr float kVeilLeft = 50.0f, kVeilMiddle = 200.0f, kVeilRight = 420.0f;
constexpr float kRowLeft = 154.0f, kValueAt = 110.0f, kStatusLeft = 122.0f, kTextGap = 6.0f;
constexpr float kSmallest = 0.6f, kLineHeight = 20.0f;

constexpr uint32_t kColour = 0xFFFFFFFF, kFocusColour = 0xFFFDE0A6; // the menus' colours 0 and 6 (0x657918)
constexpr uint32_t kDimColour = 0x60FFFFFF, kErrorColour = 0xFFFF9090;

uint32_t g_RowVtable[kNavigationSlots];
CharactersRow g_Rows[kCharactersRows];
std::wstring g_Status;
bool g_StatusError = false, g_ShowRows = false;

using EventFn = char(__fastcall*)(uint8_t*, void*, int, int);

std::string RowName(int index) { return "characters_row" + std::to_string(index); }

uint8_t* Hud()
{
    uint8_t* hud = *reinterpret_cast<uint8_t**>(uintptr_t(kHudObject));
    return hud && (*reinterpret_cast<const uint32_t*>(hud + kObjectFlags) & kObjectReady) ? hud : nullptr;
}

template <typename Fn> Fn HudSlot(uint8_t* hud, uint32_t slot)
{
    return *reinterpret_cast<Fn*>(*reinterpret_cast<uint8_t**>(hud) + slot);
}

uint32_t ScreenKey()
{
    static const uint32_t key = MenuKey(kScreenName);
    return key;
}

// --- Text ---------------------------------------------------------------------------------------------------------

// The menu font has capitals only (and its accented ones).
std::wstring Capitals(std::wstring text)
{
    for (wchar_t& c : text)
        if ((c >= L'a' && c <= L'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7))
            c = wchar_t(c - 0x20);
    return text;
}

// The widths of the menu font's characters, from the game's own table (its lines after the third: the character, then
// its box in the font's picture, x0 y0 x1 y1).
float TextWidth(const std::wstring& text)
{
    static float widths[256];
    static bool read = false;
    if (!read) {
        read = true;
        std::fill(std::begin(widths), std::end(widths), 11.0f);
        std::vector<uint8_t> table;
        if (ReadDiscResource("interfc\\fonts\\font_small_white.txt", table)) {
            std::istringstream lines(std::string(table.begin(), table.end()));
            std::string line;
            for (int number = 0; std::getline(lines, line); ++number) {
                int x0, y0, x1, y1;
                if (number >= 3 && line.size() > 2 && (std::istringstream(line.substr(1)) >> x0 >> y0 >> x1 >> y1) && x1 > x0)
                    widths[uint8_t(line[0])] = float(x1 - x0 + 1); // (x1 is the box's last column)
            }
        }
    }
    float width = 0.0f;
    for (wchar_t c : text)
        width += widths[c < 256 ? c : 0];
    return width;
}

// The text at (x, y), made smaller to fit the width, and cut when it would be too small to read.
void DrawFitted(std::wstring text, float x, float y, float width, uint32_t colour, float largest = 1.0f)
{
    if (text.empty())
        return;
    float full = TextWidth(text);
    if (full * kSmallest > width) {
        while (text.size() > 1 && TextWidth(text + L"...") * kSmallest > width)
            text.pop_back();
        text += L"...";
        full = TextWidth(text);
    }
    const float scale = full > 0.0f ? std::min(largest, width / full) : largest;
    using DrawFn = void(__cdecl*)(int, float, float, const wchar_t*, const uint32_t*, float, float);
    reinterpret_cast<DrawFn>(uintptr_t(kDrawMenuText))(1, x, y + (1.0f - scale) * kLineHeight * 0.5f, text.c_str(), &colour,
        scale, scale);
}

// --- The rows' handlers -------------------------------------------------------------------------------------------

void __fastcall RowDraw(uint8_t* self, void*, void*)
{
    const uint8_t* place = *reinterpret_cast<uint8_t**>(self + kHandlerPlace);
    const uint8_t* item = *reinterpret_cast<uint8_t**>(self + kHandlerItem);
    if (!g_ShowRows || !self[kHandlerShown] || !place || !item)
        return;
    const float x = float(*reinterpret_cast<const int16_t*>(place + kPlaceX)) / kPositionUnit;
    const float y = float(*reinterpret_cast<const int16_t*>(place + kPlaceY)) / kPositionUnit;
    static uint32_t keys[kCharactersRows] = {};
    if (!keys[0])
        for (int i = 0; i < kCharactersRows; ++i)
            keys[i] = MenuKey(RowName(i).c_str());
    const uint32_t key = *reinterpret_cast<const uint32_t*>(item + kItemKey);
    const int index = int(std::find(std::begin(keys), std::end(keys), key) - std::begin(keys));
    if (index == kCharactersRows) { // the line under the rows
        DrawFitted(g_Status, x, y, kVeilRight - x, g_StatusError ? kErrorColour : kColour, 0.75f);
        return;
    }
    const CharactersRow& row = g_Rows[index];
    const bool focused = self[kHandlerFocused] != 0;
    const uint32_t colour = !row.enabled ? kDimColour : focused ? kFocusColour : kColour;
    if (row.value.empty()) {
        DrawFitted(row.label, x, y, kVeilRight - x, colour);
        return;
    }
    DrawFitted(row.label, x, y, kValueAt - kTextGap, colour);
    DrawFitted(focused && row.enabled ? L"< " + row.value + L" >" : row.value, x + kValueAt, y, kVeilRight - x - kValueAt, colour);
}

// The game's menus hold no input here; an event that comes all the same does nothing.
char __fastcall RowEvent(uint8_t*, void*, int, int) { return 1; }

uint8_t* MakeRow()
{
    uint8_t* handler = reinterpret_cast<uint8_t*(__cdecl*)()>(uintptr_t(kMakeNavigation))();
    if (handler)
        *reinterpret_cast<uint32_t**>(handler) = g_RowVtable;
    return handler;
}
uint8_t* __fastcall MakeRowSlot(uint8_t*, void*) { return MakeRow(); }

// --- The screen's file --------------------------------------------------------------------------------------------

using Bytes = std::vector<uint8_t>;

void Append(Bytes& to, const Bytes& what) { to.insert(to.end(), what.begin(), what.end()); }

void AppendU32(Bytes& to, uint32_t value)
{
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&value);
    to.insert(to.end(), bytes, bytes + 4);
}

// A copy of one of the source's items (`row`: with its highlight bar), empty when it is not there.
Bytes Copy(const Bytes& source, const std::string& name, bool row = false)
{
    size_t begin, end;
    if (!(row ? MenuRowBlock(source, name, begin, end) : MenuItemBlock(source, name, begin, end)))
        return Bytes();
    return Bytes(source.begin() + begin, source.begin() + end);
}

bool Replace(Bytes& block, size_t from, const std::string& what, const std::string& with)
{
    size_t end = block.size();
    return MenuReplaceString(block, from, end, what, with);
}

bool Rename(Bytes& block, const std::string& from, const std::string& to)
{
    return Replace(block, 0, from, to);
}

bool Move(Bytes& block, float x, float y) { return MenuItemPosition(block, &x, &y, true); }

bool MoveDown(Bytes& block, float by)
{
    float x, y;
    return MenuItemPosition(block, &x, &y, false) && Move(block, x, y + by);
}

// A veil's size: after its picture's name, two floats (0), then the width and the height.
bool Resize(Bytes& block, float width, float height)
{
    const Bytes picture = MenuString("s_background_veil01");
    const size_t at = MenuFind(block, picture, 0, block.size());
    if (at == std::string::npos || at + picture.size() + 16 > block.size())
        return false;
    std::memcpy(block.data() + at + picture.size() + 8, &width, 4);
    std::memcpy(block.data() + at + picture.size() + 12, &height, 4);
    return true;
}

bool BuildScreen(const Bytes& source, Bytes& out)
{
    const Bytes item = MenuString("screenItem"), sets = MenuString("textureSet");
    size_t lastItem = std::string::npos;
    for (size_t at = 0; (at = MenuFind(source, item, at, source.size())) != std::string::npos; ++at)
        lastItem = at;
    const size_t firstSet = lastItem == std::string::npos ? lastItem : MenuFind(source, sets, lastItem, source.size());
    if (firstSet == std::string::npos || firstSet < lastItem + 8)
        return false;
    uint32_t between; // the count of the list before the texture sets'
    std::memcpy(&between, source.data() + firstSet - 8, 4);
    if (between != 0)
        return false;
    const size_t afterName = item.size() + 4; // past the start of an item's name
    Bytes items;
    uint32_t count = 0;
    bool good = true;
    const auto add = [&](const Bytes& block, bool changed) {
        good = good && changed && !block.empty();
        Append(items, block);
        ++count;
    };
    const auto moved = [&](const char* name, float down) {
        Bytes block = Copy(source, name);
        const bool changed = MoveDown(block, down);
        add(block, changed);
    };
    const auto veil = [&](const char* from, const std::string& name, float x, float y, float width, float height) {
        Bytes block = Copy(source, from);
        const bool changed = Move(block, x, y) && Resize(block, width, height) && Rename(block, from, name);
        add(block, changed);
    };

    // the veils: the title's and the prompts' bands across the screen, the rows' panel at the left
    const float middleTop = 146.0f - kGrow, bottomTop = 349.0f + kGrow;
    veil("blueveil", "blueveil", 0.0f, kPanelTop, 640.0f, middleTop - kPanelTop);
    veil("blueveil", "blueveil_rows", 0.0f, middleTop, kPanelRight, bottomTop - middleTop);
    veil("blueveil", "blueveil_prompts", 0.0f, bottomTop, 640.0f, kPanelBottom - bottomTop);
    moved("titleveil", -kGrow);
    veil("middleveil_a", "middleveil_a", 0.0f, middleTop, kPanelRight, 195.0f + 2.0f * kGrow);
    moved("bottomveil", kGrow);
    for (int i = 0; i <= kCharactersRows; ++i) { // the last: the line under the rows
        const float y = kVeilsTop + kRowStep * float(i);
        const std::string name = i < kCharactersRows ? RowName(i) : kStatusName;
        veil("controllerveil_a", name + "veil_a", kVeilLeft, y, kVeilMiddle - kVeilLeft, 20.0f);
        veil("controllerveil_b", name + "veil_b", kVeilMiddle, y, kVeilRight - kVeilMiddle, 20.0f);
    }

    Bytes title = Copy(source, "title");
    const bool titled = MoveDown(title, -kGrow) && Rename(title, "IDS_SETTINGS", "IDS_PORT_CHARACTERS");
    add(title, titled);
    add(Copy(source, "bar"), true); // the glow behind the focused row (the first "bar": the others are the rows' own)

    // the rows: Restore Defaults', which only does something when chosen, with its bar
    for (int i = 0; i < kCharactersRows; ++i) {
        Bytes row = Copy(source, "restoredefaults", true);
        const std::string name = RowName(i);
        const bool changed = Move(row, kRowLeft, kRowsTop + kRowStep * float(i)) && Rename(row, "restoredefaults", name) &&
            Replace(row, afterName + name.size(), "controller", RowName((i + 1) % kCharactersRows)) &&
            Replace(row, afterName + name.size(), "difficulty", RowName((i + kCharactersRows - 1) % kCharactersRows)) &&
            Rename(row, "RestoreDefaults", kRowAction);
        add(row, changed);
    }
    Bytes status = Copy(source, "restoredefaults");
    const bool made = Move(status, kStatusLeft, kRowsTop + kRowStep * float(kCharactersRows)) &&
        Rename(status, "restoredefaults", kStatusName) &&
        Rename(status, "controller", RowName(0)) && Rename(status, "difficulty", RowName(0)) &&
        Rename(status, "RestoreDefaults", kRowAction);
    if (made) {
        std::memset(status.data() + status.size() - 4, 0, 4); // without the bar, its child
        AppendU32(status, 0); // its pictures' count, which followed the bar
    }
    add(status, made);

    for (const char* prompt : { "selectbutton", "backbutton", "select", "back", "dpad", "dpad_on2", "dpad_on", "scroll" })
        moved(prompt, kGrow);
    if (!good)
        return false;

    out.assign(source.begin(), source.begin() + 4);
    Append(out, MenuString(kScreenName));
    Append(out, MenuString(RowName(0)));
    AppendU32(out, count);
    Append(out, items);
    out.insert(out.end(), source.begin() + (firstSet - 8), source.end());
    return true;
}

bool MakeScreen(const std::string& lowerName, Bytes& data)
{
    if (lowerName != kScreenFile)
        return false;
    Bytes source;
    if (ReadDiscResource(kSourceFile, source) && BuildScreen(source, data))
        return true;
    LOG_WARN("Characters screen: the Settings screen is not as expected; no Characters screen");
    data.clear();
    return false;
}

// The list of the level's menu screens, read as its HUD is set up: ours last (a screen that does not load ends the
// list), declared to the level now.
void AddScreen(Bytes& list)
{
    if (!DeclareGeneratedResource(kScreenFile, kScreenType)) {
        LOG_WARN("Characters screen: not declared to the level");
        return;
    }
    while (!list.empty() && (list.back() == '\r' || list.back() == '\n' || list.back() == 0))
        list.pop_back();
    const std::string line = std::string("\r\n") + kScreenFile;
    list.insert(list.end(), line.begin(), line.end());
}

} // namespace

const char* CharactersScreenName() { return kScreenName; }

bool CharactersScreenLoaded()
{
    const uint8_t* hud = Hud();
    if (!hud)
        return false;
    const int count = *reinterpret_cast<const int*>(hud + kHudScreenCount);
    uint8_t* const* screens = *reinterpret_cast<uint8_t* const* const*>(hud + kHudScreens);
    for (int i = 0; screens && i < count && i < 64; ++i)
        if (screens[i] && *reinterpret_cast<const uint32_t*>(screens[i] + kScreenKey) == ScreenKey())
            return true;
    return false;
}

bool PauseMenuUp()
{
    __try {
        const uint8_t* hud = Hud();
        return hud && hud[kHudPauseUp] != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static uint8_t* CurrentScreen()
{
    uint8_t* hud = PauseMenuUp() ? Hud() : nullptr;
    uint8_t* screen = hud ? *reinterpret_cast<uint8_t**>(hud + kHudCurrent) : nullptr;
    return screen && *reinterpret_cast<const uint32_t*>(screen + kScreenKey) == ScreenKey() ? screen : nullptr;
}

bool CharactersScreenUp() { return CurrentScreen() != nullptr; }

void ShowCharactersRows(bool show) { g_ShowRows = show; }

void SetCharactersRow(int index, const CharactersRow& row)
{
    if (index < 0 || index >= kCharactersRows)
        return;
    g_Rows[index] = { Capitals(row.label), Capitals(row.value), row.enabled };
}

void SetCharactersStatus(const std::wstring& text, bool error)
{
    g_Status = Capitals(text);
    g_StatusError = error;
}

void FocusCharactersRow(int index)
{
    if (uint8_t* screen = CurrentScreen()) {
        const uint32_t key = MenuKey(RowName(index).c_str());
        reinterpret_cast<char(__fastcall*)(uint8_t*, void*, const uint32_t*)>(uintptr_t(kFocusItem))(screen, nullptr, &key);
    }
}

void PlayMenuSound(int sound)
{
    if (uint8_t* hud = Hud())
        HudSlot<void(__fastcall*)(uint8_t*, void*, int)>(hud, kHudSoundSlot)(hud, nullptr, sound);
}

bool OpenPauseMenu()
{
    uint8_t* hud = Hud();
    if (!hud || hud[kHudPauseUp] || hud[kHudBusy] == 1)
        return false;
    reinterpret_cast<void(__fastcall*)(uint8_t*, void*, int)>(uintptr_t(kOpenPause))(hud, nullptr, 0);
    return true;
}

void LeaveCharactersScreen()
{
    if (CharactersScreenUp())
        if (uint8_t* hud = Hud())
            HudSlot<char(__fastcall*)(uint8_t*, void*, int, int)>(hud, kHudEventSlot)(hud, nullptr, kEventBack, 0);
}

void ResumeFromPauseMenu()
{
    if (PauseMenuUp())
        if (uint8_t* hud = Hud())
            reinterpret_cast<void(__fastcall*)(uint8_t*, void*)>(uintptr_t(kResumeGame))(hud, nullptr);
}

void ShowPausedLevelSharp(bool sharp)
{
    if (!PauseMenuUp())
        return;
    if (sharp) {
        reinterpret_cast<void(__cdecl*)()>(uintptr_t(kBlurOff))();
    } else {
        reinterpret_cast<void(__cdecl*)()>(uintptr_t(kBlurOn))();
        reinterpret_cast<void(__cdecl*)(float)>(uintptr_t(kBlurAmount))(1.0f);
    }
}

void InstallCharactersScreen()
{
    g_ShowRows = false;
    const uint32_t* navigation = reinterpret_cast<const uint32_t*>(uintptr_t(kNavigationVtable));
    if (navigation[kDrawSlot] != kNavigationDraw || navigation[kEventSlot] != kNavigationEvent ||
        navigation[kMakeSlot] != kMakeNavigation) {
        LOG_WARN("Characters screen: the pause menu's code is not as expected; no Characters screen");
        return;
    }
    std::memcpy(g_RowVtable, navigation, sizeof g_RowVtable);
    g_RowVtable[kDrawSlot] = uint32_t(reinterpret_cast<uintptr_t>(&RowDraw));
    g_RowVtable[kEventSlot] = uint32_t(reinterpret_cast<uintptr_t>(&RowEvent));
    g_RowVtable[kMakeSlot] = uint32_t(reinterpret_cast<uintptr_t>(&MakeRowSlot));
    AddHudHandler(kRowAction, &MakeRow);
    RegisterResourceGenerator(&MakeScreen);
    for (const char* list : kScreenLists)
        RegisterResourcePatch(list, &AddScreen);
}

} // namespace swrots::game
