// The Characters row of the pause menu (see pausemenu.h).
//
// The pause screen (interfc\pausescreen.xml in each level PAK, see docs/research/two-players.md) has six rows 24
// apart (Resume Game ... Quit Mission, x 154, the last at y 267), each with a highlight bar as its child (a BlueBars
// item) and two veils behind it (<row>veil_a, <row>veil_b: Veil items), and two empty bars under Quit Mission
// (darktwobars). The new row is a copy of Quit Mission's, 24 lower, over the first empty bar, with copies of its
// veils; its action and its bar's and veils' are handlers of the port's own, so that they draw nothing while the row
// is not offered.
//
// A row's handler (made by its action's prototype, slot 10): +8 its item, +0x18 whether it has the focus, +0x19
// whether it is shown; slot 3 draws it (thiscall (colours)), slot 4 takes events (thiscall (event, value): 0x23
// chosen, 0x21 up, 0x22 down). An item: +4 its name's key, +0x18 and +0x1C the keys of the items Up and Down go to
// (0x2C6290, 0x2C62A0), +0x24 its screen, +0x5C and +0x5E its position (x, y, 32 to a unit), +0x80 its handler. A
// screen: +0x2C its number of items, +0x30 the items.
//
// The game's rows go round (Quit Mission's Down is Resume Game, whose Up is Quit Mission). While the row is offered
// those two go to it instead, each frame the pause screen draws; they go back when it is not. It is offered only in
// the screen's usual layout (two players and Versus hide rows and move the others up: 0x2B1D10): Quit Mission shown,
// 24 above the new row.
//
// The row's handler is Resume Game's (0x2B2550, vtable 0x5CFCE8) with a draw and events of its own: chosen, it goes to
// the Characters screen (charscreen.h) as the rows that open a screen do (the Navigation handler's events, 0x2B3CA0,
// with the screen's key in the item, +0x20), so B there comes back to it.

#include "game/pausemenu.h"

#include <windows.h>

#include <cstring>
#include <string>
#include <vector>

#include "core/log.h"
#include "game/charscreen.h"
#include "game/menus.h"
#include "game/release.h"
#include "game/resources.h"

namespace swrots::game {

namespace {

constexpr const char* kPauseScreen = "interfc\\pausescreen.xml";
constexpr const char* kRowName = "characters";
constexpr const char* kRowText = "IDS_PORT_CHARACTERS";
constexpr const char* kRowAction = "PortCharacters";
constexpr const char* kBarAction = "PortCharactersBar";
constexpr const char* kVeilAction = "PortCharactersVeil";
constexpr const char* kVeils[] = { "quitveil_a", "quitveil_b" };
constexpr const char* kRowVeils[] = { "charactersveil_a", "charactersveil_b" };
constexpr float kRowStep = 24.0f;

constexpr int kVtableSlots = 32;
constexpr int kDrawSlot = 3, kEventSlot = 4, kMakeSlot = 10;
constexpr int kChosen = 0x23;
// Resume Game's handler
static GAME_VA(kResumeVtable, 0x005CFCE8);
static GAME_VA(kResumeDraw, 0x002B1D10);
static GAME_VA(kResumeEvent, 0x002B3D10);
static GAME_VA(kMakeResume, 0x002B2550);
// a row that opens a screen (Navigation): its events
static GAME_VA(kNavigationEvent, 0x002B3CA0);
// moves a screen's focus: thiscall screen (key*)
static GAME_VA(kFocusItem, 0x000D4070);
// a row's highlight bar (BlueBars)
static GAME_VA(kBarVtable, 0x005D49B8);
static GAME_VA(kBarDraw, 0x002C9240);
static GAME_VA(kMakeBar, 0x002C70F0);
// a veil
static GAME_VA(kVeilVtable, 0x005D4110);
static GAME_VA(kVeilDraw, 0x002C7C10);
static GAME_VA(kMakeVeil, 0x002C7050);

constexpr uint32_t kHandlerItem = 0x08, kHandlerFocused = 0x18, kHandlerShown = 0x19;
constexpr uint32_t kItemKey = 0x04, kItemUp = 0x18, kItemDown = 0x1C, kItemTarget = 0x20, kItemScreen = 0x24, kItemY = 0x5E,
    kItemHandler = 0x80;
constexpr uint32_t kScreenCount = 0x2C, kScreenItems = 0x30;
constexpr int kPositionUnit = 32;

uint32_t g_RowVtable[kVtableSlots], g_BarVtable[kVtableSlots], g_VeilVtable[kVtableSlots];
bool (*g_Shown)() = nullptr;
bool g_Offered = false; // as the row's last draw found it
uint8_t* g_Row = nullptr; // the row's handler, once drawn

using DrawFn = void(__fastcall*)(uint8_t*, void*, void*);
using EventFn = char(__fastcall*)(uint8_t*, void*, int, int);

uint8_t* ScreenItem(uint8_t* screen, uint32_t key)
{
    const int count = *reinterpret_cast<const int*>(screen + kScreenCount);
    uint8_t** items = *reinterpret_cast<uint8_t***>(screen + kScreenItems);
    if (!items || count <= 0 || count > 512)
        return nullptr;
    for (int i = 0; i < count; ++i)
        if (items[i] && *reinterpret_cast<const uint32_t*>(items[i] + kItemKey) == key)
            return items[i];
    return nullptr;
}

// In an item's Up and Down: every `from` becomes `to`.
void Relink(uint8_t* item, uint32_t from, uint32_t to)
{
    for (uint32_t at : { kItemUp, kItemDown }) {
        uint32_t* link = reinterpret_cast<uint32_t*>(item + at);
        if (*link == from)
            *link = to;
    }
}

// Whether the row is offered now, with Quit Mission's and Resume Game's links set for it.
bool Offer(uint8_t* row)
{
    uint8_t* item = *reinterpret_cast<uint8_t**>(row + kHandlerItem);
    uint8_t* screen = item ? *reinterpret_cast<uint8_t**>(item + kItemScreen) : nullptr;
    if (!screen)
        return false;
    static const uint32_t quitKey = MenuKey("quit"), resumeKey = MenuKey("resume"), rowKey = MenuKey(kRowName);
    uint8_t* quit = ScreenItem(screen, quitKey);
    uint8_t* resume = ScreenItem(screen, resumeKey);
    if (!quit || !resume)
        return false;
    const uint8_t* quitHandler = *reinterpret_cast<uint8_t* const*>(quit + kItemHandler);
    const bool usualLayout = quitHandler && quitHandler[kHandlerShown] &&
        *reinterpret_cast<const int16_t*>(item + kItemY) - *reinterpret_cast<const int16_t*>(quit + kItemY) ==
            int(kRowStep) * kPositionUnit;
    // (with the focus on it, it stays until the focus leaves: the cheats turned off under it)
    const bool offered = usualLayout && CharactersScreenLoaded() && ((g_Shown && g_Shown()) || row[kHandlerFocused]);
    if (offered) {
        Relink(quit, resumeKey, rowKey);
        Relink(resume, quitKey, rowKey);
    } else {
        Relink(quit, rowKey, resumeKey);
        Relink(resume, rowKey, quitKey);
    }
    return offered;
}

void __fastcall RowDraw(uint8_t* self, void*, void* colours)
{
    const bool offered = Offer(self);
    if (offered != g_Offered)
        LOG_INFO("Pause menu: the Characters row is %s", offered ? "offered" : "not offered");
    g_Offered = offered;
    g_Row = self;
    if (offered)
        reinterpret_cast<DrawFn>(uintptr_t(kResumeDraw))(self, nullptr, colours);
}

char __fastcall RowEvent(uint8_t* self, void*, int event, int value)
{
    if (event != kChosen)
        return reinterpret_cast<EventFn>(uintptr_t(kResumeEvent))(self, nullptr, event, value);
    uint8_t* item = *reinterpret_cast<uint8_t**>(self + kHandlerItem);
    if (!g_Offered || !item)
        return 1;
    LOG_INFO("Pause menu: Characters chosen");
    static const uint32_t target = MenuKey(CharactersScreenName());
    *reinterpret_cast<uint32_t*>(item + kItemTarget) = target;
    return reinterpret_cast<EventFn>(uintptr_t(kNavigationEvent))(self, nullptr, event, value);
}

void __fastcall BarDraw(uint8_t* self, void*, void* colours)
{
    if (g_Offered)
        reinterpret_cast<DrawFn>(uintptr_t(kBarDraw))(self, nullptr, colours);
}

void __fastcall VeilDraw(uint8_t* self, void*, void* colours)
{
    if (g_Offered)
        reinterpret_cast<DrawFn>(uintptr_t(kVeilDraw))(self, nullptr, colours);
}

uint8_t* Make(uint32_t maker, uint32_t* vtable)
{
    uint8_t* handler = reinterpret_cast<uint8_t*(__cdecl*)()>(uintptr_t(maker))();
    if (handler)
        *reinterpret_cast<uint32_t**>(handler) = vtable;
    return handler;
}

uint8_t* MakeRow() { return Make(kMakeResume, g_RowVtable); }
uint8_t* MakeBar() { return Make(kMakeBar, g_BarVtable); }
uint8_t* MakeVeil() { return Make(kMakeVeil, g_VeilVtable); }
uint8_t* __fastcall MakeRowSlot(uint8_t*, void*) { return MakeRow(); }
uint8_t* __fastcall MakeBarSlot(uint8_t*, void*) { return MakeBar(); }
uint8_t* __fastcall MakeVeilSlot(uint8_t*, void*) { return MakeVeil(); }

// --- The screen's file ---------------------------------------------------------------------------------------------

bool Lower(std::vector<uint8_t>& block, float step)
{
    float x, y;
    if (!MenuItemPosition(block, &x, &y, false))
        return false;
    y += step;
    return MenuItemPosition(block, &x, &y, true);
}

bool PatchPauseScreen(std::vector<uint8_t>& data)
{
    size_t quit, quitEnd, existing, existingEnd;
    if (!MenuRowBlock(data, "quit", quit, quitEnd) || MenuRowBlock(data, kRowName, existing, existingEnd))
        return false;
    const size_t nameAt = MenuString("screenItem").size();
    // the row: Quit Mission's with its bar, lower; after its name: its text, Down (Resume Game, as Quit Mission's),
    // Up (Quit Mission), its action; then its bar's action
    std::vector<uint8_t> row(data.begin() + quit, data.begin() + quitEnd);
    size_t rowEnd = row.size();
    if (!Lower(row, kRowStep) || !MenuReplaceString(row, 0, rowEnd, "quit", kRowName) ||
        !MenuReplaceString(row, nameAt + 8, rowEnd, "IDS_PAUSE_QUIT_MISSION", kRowText) ||
        !MenuReplaceString(row, nameAt + 8, rowEnd, "restart", "quit") ||
        !MenuReplaceString(row, nameAt + 8, rowEnd, "Quit", kRowAction) ||
        !MenuReplaceString(row, nameAt + 8, rowEnd, "BlueBars", kBarAction))
        return false;
    // its veils: Quit Mission's, as much lower
    std::vector<uint8_t> veils;
    size_t veilsAt = 0;
    for (int i = 0; i < 2; ++i) {
        size_t begin, end;
        if (!MenuItemBlock(data, kVeils[i], begin, end) || end > quit)
            return false;
        std::vector<uint8_t> veil(data.begin() + begin, data.begin() + end);
        size_t veilEnd = veil.size();
        if (!Lower(veil, kRowStep) || !MenuReplaceString(veil, 0, veilEnd, kVeils[i], kRowVeils[i]) ||
            !MenuReplaceString(veil, nameAt + 8, veilEnd, "Veil", kVeilAction))
            return false;
        veils.insert(veils.end(), veil.begin(), veil.end());
        veilsAt = end;
    }
    // the row after Quit Mission's (the later place first: it moves nothing before it), the veils after its veils
    data.insert(data.begin() + quitEnd, row.begin(), row.end());
    data.insert(data.begin() + veilsAt, veils.begin(), veils.end());
    return MenuAddItems(data, 3);
}

void PatchPauseScreenResource(std::vector<uint8_t>& data)
{
    std::vector<uint8_t> copy = data;
    if (PatchPauseScreen(copy)) {
        data.swap(copy);
        LOG_INFO("Pause menu: the pause screen has a Characters row");
    } else {
        LOG_WARN("Pause menu: the pause screen is not as expected; no Characters row");
    }
}

const wchar_t* LocalText()
{
    switch (ConsoleLanguage()) {
    case 3: return L"Charaktere";
    case 4: return L"Personnages";
    case 5: return L"Personajes";
    case 6: return L"Personaggi";
    default: return L"Characters";
    }
}

} // namespace

bool ChooseCharactersRow()
{
    uint8_t* row = g_Offered ? g_Row : nullptr;
    if (!row || !PauseMenuUp())
        return false;
    uint8_t* item = *reinterpret_cast<uint8_t**>(row + kHandlerItem);
    uint8_t* screen = item ? *reinterpret_cast<uint8_t**>(item + kItemScreen) : nullptr;
    if (!screen)
        return false;
    reinterpret_cast<char(__fastcall*)(uint8_t*, void*, const uint32_t*)>(uintptr_t(kFocusItem))(screen, nullptr,
        reinterpret_cast<const uint32_t*>(item + kItemKey));
    RowEvent(row, nullptr, kChosen, 0);
    return true;
}

void InstallPauseMenu(bool (*shown)())
{
    g_Shown = shown;
    g_Row = nullptr;
    g_Offered = false;
    const uint32_t* resume = reinterpret_cast<const uint32_t*>(uintptr_t(kResumeVtable));
    const uint32_t* bar = reinterpret_cast<const uint32_t*>(uintptr_t(kBarVtable));
    const uint32_t* veil = reinterpret_cast<const uint32_t*>(uintptr_t(kVeilVtable));
    if (resume[kDrawSlot] != kResumeDraw || resume[kEventSlot] != kResumeEvent || resume[kMakeSlot] != kMakeResume ||
        bar[kDrawSlot] != kBarDraw || bar[kMakeSlot] != kMakeBar || veil[kDrawSlot] != kVeilDraw ||
        veil[kMakeSlot] != kMakeVeil) {
        LOG_WARN("Pause menu: the pause screen's code is not as expected; no Characters row");
        return;
    }
    std::memcpy(g_RowVtable, resume, sizeof g_RowVtable);
    g_RowVtable[kDrawSlot] = uint32_t(reinterpret_cast<uintptr_t>(&RowDraw));
    g_RowVtable[kEventSlot] = uint32_t(reinterpret_cast<uintptr_t>(&RowEvent));
    g_RowVtable[kMakeSlot] = uint32_t(reinterpret_cast<uintptr_t>(&MakeRowSlot));
    std::memcpy(g_BarVtable, bar, sizeof g_BarVtable);
    g_BarVtable[kDrawSlot] = uint32_t(reinterpret_cast<uintptr_t>(&BarDraw));
    g_BarVtable[kMakeSlot] = uint32_t(reinterpret_cast<uintptr_t>(&MakeBarSlot));
    std::memcpy(g_VeilVtable, veil, sizeof g_VeilVtable);
    g_VeilVtable[kDrawSlot] = uint32_t(reinterpret_cast<uintptr_t>(&VeilDraw));
    g_VeilVtable[kMakeSlot] = uint32_t(reinterpret_cast<uintptr_t>(&MakeVeilSlot));
    SetMenuText(kRowText, LocalText());
    AddHudHandler(kRowAction, &MakeRow);
    AddHudHandler(kBarAction, &MakeBar);
    AddHudHandler(kVeilAction, &MakeVeil);
    RegisterResourcePatch(kPauseScreen, &PatchPauseScreenResource);
}

} // namespace swrots::game
