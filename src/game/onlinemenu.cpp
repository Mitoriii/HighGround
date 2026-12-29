// Online play in the game's main menu (see onlinemenu.h).
//
// The main menu (main_menu.xbl_xml) has four top-level rows, MainMenuButton items 24 apart from y 179: Single Player,
// Multi Player, Settings, Features (each a text id, its down and up neighbours, and for Settings the screen it opens),
// with a veil behind each row and a fifth veil (debugveil, y 277) spare. A row "online" is put between Multi Player and
// Settings: a copy of Multi Player's (its bar and submenu), its submenu
// four entries of the port's (Host Game, Join Game, Public Rooms, Online Settings); Settings and Features move one row
// down, and the neighbours are linked through it.
//
// The port's screens are the Settings screen's (BuildSettingsScreen), with text of the port's own drawn on them where
// rows of a label and a value are not enough (MenuTextAt):
// - "online_roomsettings": Host Game's settings before the room is made (name, visibility, mode, arena, rounds, time,
//   rematch, then Create Room; kept in [Online]), a line under them telling what the row under the cursor does; and in
//   the room, Room Settings (the host's).
// - "online_room": the room (both players): the match, the room code (A copies it), Room Settings, the players'
//   table (name, connection, Ready), then what is awaited. X: Ready (both ready: the match starts).
//   B asks, in the game's Yes/No popup, whether to close the room (the host) or leave it (the guest).
// - "online_public": the public rooms as a table (room, host, mode, players), the open ones first, eight at a time; X
//   refreshes the list. Without a room, why and what to do.
// - "online_code": the game's code screen (codes.xbl_xml: the Settings > Codes keyboard, CodesKeyboard: A-Z, 0-9, Back,
//   Space, Done) with a keyboard of the port's own (made by 0x2D1740, vtable 0x5D61E0) whose Done (slot 29) joins with
//   the code typed (15 letters: its init, slot 0, sets the length, +0x24) and which takes Ctrl+V or Y (the clipboard's
//   code). Its text is wide characters at +0x28 (16), +0x48 the end, +0x50/+0x54/+0x58 its Back, Space and Done keys'
//   handlers (their +0x20 set while the text is empty). The same keyboard types the player's name and the room's.
// - "online_settings": the player's name ([Online] Name; by default the profile's).

#include "game/onlinemenu.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <iterator>

#include "core/log.h"
#include "d3d/d3d.h"
#include "core/patch.h"
#include "core/saves.h"
#include "core/window.h"
#include "game/characters.h"
#include "game/devmap.h"
#include "game/frontend.h"
#include "game/lang.h"
#include "game/menus.h"
#include "game/resources.h"
#include "game/prompts.h"
#include "game/versus.h"
#include "input/controls.h"
#include "kernel/kernel.h"
#include "net/lobby.h"
#include "net/session.h"
#include "net/transport.h"
#include "game/release.h"

namespace swrots::game {

namespace {

void CoopAllUnlocked(bool all); // (the online Cooperative select's missions, all unlocked or the game's own lock)

constexpr const char* kRowName = "online";
constexpr const char* kRowText = "IDS_PORT_ONLINE";
constexpr const char* kCodeScreen = "online_code";
constexpr const char* kCodeFile = "interfc\\front_end\\xml\\online_code.xml";
constexpr const char* kCodesFile = "interfc\\front_end\\xml\\codes.xml";
constexpr const char* kSettingsFile = "interfc\\front_end\\xml\\settings.xml";

// settings.ini, next to the game
std::wstring SettingsIni()
{
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring ini = path;
    return ini.substr(0, ini.find_last_of(L"\\/")) + L"\\settings.ini";
}
constexpr float kRowStep = 24.0f;

// --- The main menu's row ---------------------------------------------------------------------------------------------
// An item's y: after "screenItem", its name, a u32 and its x.
size_t ItemY(const std::vector<uint8_t>& data, size_t item)
{
    uint32_t nameLength;
    std::memcpy(&nameLength, data.data() + item + 14, 4);
    return item + 14 + 4 + nameLength + 4 + 4;
}

void MoveItem(std::vector<uint8_t>& data, size_t item, float by)
{
    float y;
    const size_t at = ItemY(data, item);
    std::memcpy(&y, data.data() + at, 4);
    y += by;
    std::memcpy(data.data() + at, &y, 4);
}

// A length-prefixed string of the menu's format at `at`: its text (false when there is none that looks like one).
bool ReadMenuString(const std::vector<uint8_t>& data, size_t at, std::string& text)
{
    if (at + 4 > data.size())
        return false;
    uint32_t n;
    std::memcpy(&n, data.data() + at, 4);
    if (n == 0 || n > 64 || at + 4 + n > data.size())
        return false;
    text.assign(reinterpret_cast<const char*>(data.data()) + at + 4, n);
    for (char c : text)
        if (c < 0x20 || c > 0x7E)
            return false;
    return true;
}

// A copy of a submenu entry (MainMenuSwitchScreenButton and its bar) as another. An entry: "screenItem", its name, its
// place (x, y), ..., its text id, 17 bytes, then its down and up neighbours' names and its screen's (then its id).
bool MakeEntry(const std::vector<uint8_t>& from, const char* name, const char* text, const char* down, const char* up,
    const char* screen, float y, std::vector<uint8_t>& out)
{
    const size_t nameAt = MenuString("screenItem").size();
    std::string oldName, oldText;
    if (!ReadMenuString(from, nameAt, oldName))
        return false;
    std::vector<uint8_t> entry = from;
    size_t end = entry.size();
    if (!MenuReplaceString(entry, 0, end, oldName, name))
        return false;
    // the text id: the first IDS_ string after the name
    const std::vector<uint8_t> ids = { 'I', 'D', 'S', '_' };
    size_t textAt = std::string::npos;
    for (size_t i = nameAt + 4; i + 8 < entry.size(); ++i)
        if (std::memcmp(entry.data() + i + 4, ids.data(), 4) == 0 && ReadMenuString(entry, i, oldText)) {
            textAt = i;
            break;
        }
    if (textAt == std::string::npos || !MenuReplaceString(entry, textAt, end, oldText, text))
        return false;
    const size_t linksAt = textAt + 4 + std::strlen(text) + 17;
    std::string oldDown, oldUp, oldScreen;
    if (!ReadMenuString(entry, linksAt, oldDown) || !ReadMenuString(entry, linksAt + 4 + oldDown.size(), oldUp) ||
        !ReadMenuString(entry, linksAt + 8 + oldDown.size() + oldUp.size(), oldScreen))
        return false;
    const size_t linksEnd = linksAt + 12 + oldDown.size() + oldUp.size() + oldScreen.size();
    std::vector<uint8_t> links;
    for (const char* t : { down, up, screen }) {
        const std::vector<uint8_t> str = MenuString(t);
        links.insert(links.end(), str.begin(), str.end());
    }
    entry.erase(entry.begin() + linksAt, entry.begin() + linksEnd);
    entry.insert(entry.begin() + linksAt, links.begin(), links.end());
    float x, oldY;
    if (!MenuItemPosition(entry, &x, &oldY, false))
        return false;
    MenuItemPosition(entry, &x, &y, true);
    out.insert(out.end(), entry.begin(), entry.end());
    return true;
}

bool PatchRows(std::vector<uint8_t>& data)
{
    size_t settings, settingsEnd, multi, multiEnd, features, featuresEnd, existing, existingEnd;
    if (!MenuRowBlock(data, "settings", settings, settingsEnd) || !MenuRowBlock(data, "multiplayer", multi, multiEnd) ||
        !MenuRowBlock(data, "features", features, featuresEnd) || MenuRowBlock(data, kRowName, existing, existingEnd) ||
        !(multi < settings && settings < features)) {
        LOG_WARN("Online menu: the main menu is not as expected; no Online entry");
        return false;
    }
    const size_t nameAt = MenuString("screenItem").size();
    // The new row: Multi Player's whole (its row, bar, submenu and entries, up to Settings: Versus and
    // Cooperative), as Online with a submenu of four: Host Game, Join
    // Game, Public Rooms, Online Settings (their choice is the port's own: SwitchEvent). The submenu ends with bytes
    // of its own after its last entry's bar (each entry's bar as long as Versus's).
    std::vector<uint8_t> tree(data.begin() + multi, data.begin() + settings);
    const std::vector<uint8_t> item = MenuString("screenItem");
    size_t versus, versusEnd, sub, subEnd;
    if (!MenuRowBlock(tree, "versus", versus, versusEnd) || !MenuRowBlock(tree, "multiplayersubmenu", sub, subEnd) ||
        sub >= versus) {
        LOG_WARN("Online menu: the Multi Player row is not as expected; no Online entry");
        return false;
    }
    const size_t versusBar = MenuFind(tree, item, versus + 1, versusEnd);
    size_t lastBar = std::string::npos;
    for (size_t at = MenuFind(tree, item, versus, tree.size()); at != std::string::npos;
         at = MenuFind(tree, item, at + 1, tree.size()))
        lastBar = at;
    if (versusBar == std::string::npos || lastBar == std::string::npos ||
        lastBar + (versusEnd - versusBar) > tree.size()) {
        LOG_WARN("Online menu: the Multi Player submenu is not as expected; no Online entry");
        return false;
    }
    const std::vector<uint8_t> tail(tree.begin() + lastBar + (versusEnd - versusBar), tree.end());
    const std::vector<uint8_t> versusBlock(tree.begin() + versus, tree.begin() + versusEnd);
    float x, y0;
    if (!MenuItemPosition(const_cast<std::vector<uint8_t>&>(versusBlock), &x, &y0, false))
        return false;
    static const char* const kEntries[4][5] = {
        { "mmonlinehost", "IDS_PORT_ONLINE_HOST", "mmonlinejoin", "mmonlinesettings", "online_roomsettings" },
        { "mmonlinejoin", "IDS_PORT_ONLINE_JOIN", "mmonlinepublic", "mmonlinehost", "online_code" },
        { "mmonlinepublic", "IDS_PORT_ONLINE_PUBLIC", "mmonlinesettings", "mmonlinejoin", "online_public" },
        { "mmonlinesettings", "IDS_PORT_ONLINE_SETTINGS", "mmonlinehost", "mmonlinepublic", "online_settings" },
    };
    std::vector<uint8_t> entries;
    for (int i = 0; i < 4; ++i)
        if (!MakeEntry(versusBlock, kEntries[i][0], kEntries[i][1], kEntries[i][2], kEntries[i][3], kEntries[i][4],
                y0 + kRowStep * float(i), entries)) {
            LOG_WARN("Online menu: the Versus entry is not as expected; no Online entry");
            return false;
        }
    std::vector<uint8_t> row(tree.begin(), tree.begin() + versus);
    // the submenu's children: the u32 before its first one
    uint32_t children = 4;
    std::memcpy(row.data() + row.size() - 4, &children, 4);
    size_t rowEnd = row.size();
    bool ok = MenuReplaceString(row, 0, rowEnd, "multiplayer", kRowName) &&
              MenuReplaceString(row, nameAt + 4, rowEnd, "IDS_MULTI_PLAYER", kRowText) &&
              MenuReplaceString(row, nameAt + 4, rowEnd, "singleplayer", "multiplayer") && // up (down: Settings)
              MenuReplaceString(row, nameAt + 4, rowEnd, "multiplayersubmenu", "onlinesubmenu");
    if (!ok) {
        LOG_WARN("Online menu: the Multi Player row's strings are not as expected; no Online entry");
        return false;
    }
    MoveItem(row, 0, kRowStep); // Multi Player's place, one row lower (its children's places are its own)
    row.insert(row.end(), entries.begin(), entries.end());
    row.insert(row.end(), tail.begin(), tail.end());
    // the edits from the last back (each moves only what follows it): Features one row lower; Settings one row lower,
    // up the new row; the new row before Settings; Multi Player's down the new row
    size_t quit, quitEnd; // the port's Quit Game row (quitmenu.h), below Features
    if (MenuRowBlock(data, "quitgame", quit, quitEnd) && quit > features)
        MoveItem(data, quit, kRowStep);
    MoveItem(data, features, kRowStep);
    MoveItem(data, settings, kRowStep);
    size_t settingsLinks = settingsEnd;
    if (!MenuReplaceString(data, settings + nameAt + 4, settingsLinks, "multiplayer", kRowName)) {
        LOG_WARN("Online menu: the Settings row's links are not as expected; no Online entry");
        return false;
    }
    data.insert(data.begin() + settings, row.begin(), row.end());
    size_t multiLinks = settings;
    if (!MenuReplaceString(data, multi + nameAt + 4, multiLinks, "settings", kRowName)) {
        LOG_WARN("Online menu: the Multi Player row's links are not as expected; no Online entry");
        return false;
    }
    // the screen's item count, after its name and its first item's
    uint32_t nameLength, firstLength;
    std::memcpy(&nameLength, data.data() + 4, 4);
    if (8 + nameLength >= data.size())
        return false;
    std::memcpy(&firstLength, data.data() + 4 + 4 + nameLength, 4);
    const size_t countAt = 4 + 4 + nameLength + 4 + firstLength;
    uint32_t items;
    std::memcpy(&items, data.data() + countAt, 4);
    ++items;
    std::memcpy(data.data() + countAt, &items, 4);
    LOG_INFO("Online menu: the main menu has an Online entry and its submenu");
    return true;
}

// The game's own popup on the main menu (for "connection lost"): the Settings screen's DefaultPopup item (it uses no
// texture set), put after the main menu's last item (its own YesNoPopup). A screen: its name, its default focus, its
// items (their count, then each), its transition controllers (the same; none on the main menu), its texture sets
// (the same): the item goes before the transition controllers' count, the word before the texture sets' count.
bool AddMainMenuPopup(std::vector<uint8_t>& data)
{
    std::vector<uint8_t> settings;
    if (!ReadDiscResource(kSettingsFile, settings))
        return false;
    const std::vector<uint8_t> item = MenuString("screenItem");
    std::vector<uint8_t> popupTag = item;
    const std::vector<uint8_t> popupName = MenuString("DefaultPopup");
    popupTag.insert(popupTag.end(), popupName.begin(), popupName.end());
    const size_t popup = MenuFind(settings, popupTag, 0, settings.size());
    const size_t popupEnd = popup == std::string::npos ? popup : MenuFind(settings, item, popup + 1, settings.size());
    const size_t menuSets = MenuFind(data, MenuString("textureSet"), 0, data.size());
    uint32_t transitions = 1;
    if (menuSets != std::string::npos && menuSets >= 8)
        std::memcpy(&transitions, data.data() + menuSets - 8, 4);
    if (popupEnd == std::string::npos || menuSets == std::string::npos || menuSets < 8 || transitions != 0 ||
        MenuFind(data, popupTag, 0, data.size()) != std::string::npos ||
        std::memcmp(settings.data(), data.data(), 4) != 0) // the same make: the same first word
        return false;
    // the popup's own block (no child, no texture set)
    if (popupEnd - popup > 400 || MenuFind(settings, MenuString("textureSet"), popup, popupEnd) != std::string::npos)
        return false;
    const std::vector<uint8_t> block(settings.begin() + popup, settings.begin() + popupEnd);
    data.insert(data.begin() + (menuSets - 8), block.begin(), block.end());
    uint32_t nameLength, firstLength, items;
    std::memcpy(&nameLength, data.data() + 4, 4);
    std::memcpy(&firstLength, data.data() + 4 + 4 + nameLength, 4);
    const size_t countAt = 4 + 4 + nameLength + 4 + firstLength;
    std::memcpy(&items, data.data() + countAt, 4);
    ++items;
    std::memcpy(data.data() + countAt, &items, 4);
    LOG_INFO("Online menu: the main menu has the game's popup");
    return true;
}

// --- The main menu's intro ------------------------------------------------------------------------------------------
// The main menu's intro (MainMenuIntro, vtable 0x5D55F0) animates its rows: its init (slot 0, 0x2CCBB0) lists their
// handlers (each row item's +0x80) in a vector at +0x3C ({capacity, count, data}; push 0x13130), found by name
// (0xD40C0, thiscall on the screen [[+8]+0x24], (const char*) -> item): Single Player, Multi Player, Settings,
// Features. The Online row is put in that list after Multi Player, so it comes in with the others.
static GAME_VA(kIntroVtable, 0x005D55F0);
static GAME_VA(kIntroInit, 0x002CCBB0);
static GAME_VA(kFindItem, 0x000D40C0);
static GAME_VA(kVectorPush, 0x00013130);

// What the slot held when hooked: the game's init, or another of the port's hooks (quitmenu.cpp's, which adds the
// Quit Game row after Features), called on.
uint32_t g_PrevIntroInit = 0;

void __fastcall IntroInit(uint8_t* intro, void*)
{
    reinterpret_cast<void(__fastcall*)(uint8_t*, void*)>(uintptr_t(g_PrevIntroInit))(intro, nullptr);
    __try {
        uint8_t* owner = *reinterpret_cast<uint8_t**>(intro + 8);
        uint8_t* screen = owner ? *reinterpret_cast<uint8_t**>(owner + 0x24) : nullptr;
        uint8_t* item = screen ? reinterpret_cast<uint8_t*(__fastcall*)(uint8_t*, void*, const char*)>(
                                     uintptr_t(kFindItem))(screen, nullptr, kRowName)
                               : nullptr;
        if (!item)
            return;
        uint32_t handler = *reinterpret_cast<uint32_t*>(item + 0x80);
        uint8_t* list = intro + 0x3C;
        reinterpret_cast<void(__fastcall*)(uint8_t*, void*, const uint32_t*)>(uintptr_t(kVectorPush))(list, nullptr,
            &handler);
        const uint32_t count = *reinterpret_cast<uint32_t*>(list + 4);
        uint32_t* data = *reinterpret_cast<uint32_t**>(list + 8);
        if (count >= 3 && data) { // after Multi Player: [sp, mp, online, settings, features(, quit game)]
            const uint32_t last = data[count - 1];
            for (uint32_t i = count - 1; i > 2; --i)
                data[i] = data[i - 1];
            data[2] = last;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        LOG_WARN("Online menu: the main menu's intro is not as expected");
    }
}

// --- The screens' texts ----------------------------------------------------------------------------------------------
std::string g_Typed;      // the guest's code, as typed
std::string g_Copied;     // the room code last put on the clipboard
std::string g_Note;       // a note of the menu's own (a code refused)
ULONGLONG g_CopiedAt = 0; // when it was (the Room Code row says so for 2 s, in the code's place)

std::wstring Wide(const std::string& text)
{
    return WideText(text); // (the port's texts are UTF-8: lang.h)
}

bool CopyToClipboard(const std::string& text)
{
    if (RunningInBackground()) // (unattended tests leave the desktop alone, its clipboard too)
        return true;
    if (!OpenClipboard(GameWindow()))
        return false;
    EmptyClipboard();
    const std::wstring wide = Wide(text);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (wide.size() + 1) * sizeof(wchar_t));
    bool ok = false;
    if (memory) {
        std::memcpy(GlobalLock(memory), wide.c_str(), (wide.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(memory);
        ok = SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
        if (!ok)
            GlobalFree(memory);
    }
    CloseClipboard();
    return ok;
}

std::string ClipboardText()
{
    std::string text;
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(GameWindow()))
        return text;
    if (HANDLE data = GetClipboardData(CF_UNICODETEXT)) {
        if (const wchar_t* w = static_cast<const wchar_t*>(GlobalLock(data))) {
            for (size_t i = 0; w[i] && i < 256; ++i)
                text += w[i] < 128 ? char(w[i]) : '?';
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
    return text;
}

// A name (plain ASCII: the keyboard's letters) cut and in capitals.
std::string Shorten(std::string text, size_t most)
{
    if (text.size() > most)
        text = text.substr(0, most - 3) + "...";
    for (char& c : text)
        if (c >= 'a' && c <= 'z')
            c = char(c - 'a' + 'A');
    return text;
}

// Why a session could not start or ended, for the player: net's own words (its log's, in English, and the other PC's
// as they come) as a text of the menus. `otherwise`: for the rest.
std::string PlayerReason(const std::string& why, const char* otherwise)
{
    static const struct { const char* part; const char* text; } kReasons[] = {
        { "another version of the port", N_("Please update your game to play online.") },
        { "another build of the port", N_("Please update your game to play online.") },
        { "game files differ", N_("Your game's version is different from the host's.") },
        { "no answer from the host", N_("No answer from the host. Check the room code or the Public Rooms list.") },
        { "no UDP port free", N_("Online play could not start.") },
        { "room code is not right", N_("This room code is not right.") },
        { "came damaged", N_("The match could not be prepared on this PC.") },
        { "could not be unpacked", N_("The match could not be prepared on this PC.") },
        { "memory has no room", N_("The match could not be prepared on this PC.") },
        { "connection lost", N_("The connection to the other player was lost.") },
        { "other player left", N_("The other player left the room.") },
    };
    for (const auto& r : kReasons)
        if (why.find(r.part) != std::string::npos)
            return T(r.text);
    return T(otherwise);
}

// --- The rows of the screens ------------------------------------------------------------------------------------------
// "online_settings": the player's name. "online_room" (both players, from Host Game or a join on): the mode, the arena,
// Room Settings, the two players, the room code, Ready (both players ready: the match starts). Back leaves.
// "online_roomsettings": the room's settings (the host's).
// "online_public": the public rooms.
enum Screen { kOnline, kSettingsScreen, kRoom, kPublicScreen, kRoomSettingsScreen, kScreenCount };
// (The Online screen is gone: Online is the main menu's submenu; its back and its popups are the main menu's.)
constexpr const char* kScreenNames[kScreenCount] = { "main_menu", "online_settings", "online_room", "online_public",
    "online_roomsettings" };
constexpr const char* kPublicFileName = "interfc\\front_end\\xml\\online_public.xml";
constexpr const char* kSettingsFileName = "interfc\\front_end\\xml\\online_settings.xml";
constexpr const char* kRoomFileName = "interfc\\front_end\\xml\\online_room.xml";
constexpr const char* kRoomSettingsFileName = "interfc\\front_end\\xml\\online_roomsettings.xml";

enum Row {
    kHost, kJoin, kSettings, kStatus,
    kName,
    kMode, kCode, kRoomSettings, kGap, kPlayer1, kPlayer2,
    kRoomName, kPublic, kGameMode, kArena, kRounds, kTime, kRematch, kCreate, // Arena to Rematch: Versus only
    kPubStatus, kPub0, kPubLast = kPub0 + 7,
    kRowCount
};
struct RowDef {
    const char* name;
    const char* text;
    bool button;
    Screen screen;
};
constexpr RowDef kRowDefs[kRowCount] = {
    { "onlinehost", "IDS_PORT_ONLINE_HOST", true, kOnline },
    { "onlinejoin", "IDS_PORT_ONLINE_JOIN", true, kOnline },
    { "onlinesettings", "IDS_PORT_ONLINE_SETTINGS", true, kOnline },
    { "onlinestatus", "IDS_PORT_ONLINE_STATUS", false, kOnline },
    { "onlinename", "IDS_PORT_ONLINE_NAME", false, kSettingsScreen },
    { "roommode", "IDS_PORT_ROOM_MODE", false, kRoom },
    { "roomcode", "IDS_PORT_ROOM_CODE", false, kRoom },
    { "roomsettings", "IDS_PORT_ROOM_SETTINGS", true, kRoom },
    { "roomgap", "IDS_PORT_ROOM_GAP", false, kRoom }, // the players' table's header
    { "roomp1", "IDS_PORT_ROOM_P1", false, kRoom },
    { "roomp2", "IDS_PORT_ROOM_P2", false, kRoom },
    { "roomname", "IDS_PORT_ROOM_NAME", false, kRoomSettingsScreen },
    { "roompublic", "IDS_PORT_ROOM_PUBLIC", false, kRoomSettingsScreen },
    { "roomgamemode", "IDS_PORT_ROOM_GAMEMODE", false, kRoomSettingsScreen },
    { "roomarena", "IDS_PORT_ROOM_ARENA", false, kRoomSettingsScreen },
    { "roomrounds", "IDS_PORT_ROOM_ROUNDS", false, kRoomSettingsScreen },
    { "roomtime", "IDS_PORT_ROOM_TIME", false, kRoomSettingsScreen }, // a round's time limit
    { "roomrematch", "IDS_PORT_ROOM_REMATCH", false, kRoomSettingsScreen },
    { "roomcreate", "IDS_PORT_ROOM_CREATE", true, kRoomSettingsScreen }, // Host Game's alone (g_HostForm)
    { "pubstatus", "IDS_PORT_PUB_STATUS", false, kPublicScreen },
    { "pubroom1", "IDS_PORT_PUB_ROOM1", false, kPublicScreen },
    { "pubroom2", "IDS_PORT_PUB_ROOM2", false, kPublicScreen },
    { "pubroom3", "IDS_PORT_PUB_ROOM3", false, kPublicScreen },
    { "pubroom4", "IDS_PORT_PUB_ROOM4", false, kPublicScreen },
    { "pubroom5", "IDS_PORT_PUB_ROOM5", false, kPublicScreen },
    { "pubroom6", "IDS_PORT_PUB_ROOM6", false, kPublicScreen },
    { "pubroom7", "IDS_PORT_PUB_ROOM7", false, kPublicScreen },
    { "pubroom8", "IDS_PORT_PUB_ROOM8", false, kPublicScreen },
};
static_assert(sizeof(kRowDefs) / sizeof(kRowDefs[0]) == kRowCount, "a row each");

// Public Rooms: the lobby's last list, the open rooms first; the rows show eight of them, from g_PubOffset on (the
// cursor past the first or the last one scrolls).
constexpr int kPubRows = kPubLast - kPub0 + 1;
std::vector<net::PublicRoom> g_PubRooms;
std::string g_PubStatus;   // a word on the list ("" when it is fine: net::LobbyRooms)
int g_PubOffset = 0;
int g_PubCursor = 0;       // the row the cursor is on (0-7), and its room's code: it stays under the cursor as the
std::string g_PubSelected; // list changes

bool RoomFull(const net::PublicRoom& r)
{
    return r.players >= r.slots;
}

// The room a row shows (null: none).
const net::PublicRoom* RoomOfRow(int row)
{
    const size_t i = size_t(g_PubOffset + row - kPub0);
    return row >= kPub0 && row <= kPubLast && i < g_PubRooms.size() ? &g_PubRooms[i] : nullptr;
}

void TakePublicRooms()
{
    net::LobbyRooms(g_PubRooms, g_PubStatus);
    std::stable_sort(g_PubRooms.begin(), g_PubRooms.end(), [](const net::PublicRoom& a, const net::PublicRoom& b) {
        return RoomFull(a) != RoomFull(b) ? RoomFull(b) : a.name != b.name ? a.name < b.name : a.code < b.code;
    });
    const int count = int(g_PubRooms.size());
    g_PubOffset = std::clamp(g_PubOffset, 0, std::max(0, count - kPubRows));
    const auto at = std::find_if(g_PubRooms.begin(), g_PubRooms.end(),
        [](const net::PublicRoom& r) { return r.code == g_PubSelected; });
    if (g_PubSelected.empty() || at == g_PubRooms.end())
        return;
    const int from = int(at - g_PubRooms.begin()), to = std::min(g_PubOffset + g_PubCursor, count - 1);
    if (from < to)
        std::rotate(at, at + 1, g_PubRooms.begin() + to + 1);
    else
        std::rotate(g_PubRooms.begin() + to, at, at + 1);
}

// Host Game: the Room Settings screen before the room is made (its settings kept from the last time, Create Room under
// them); the same screen in the room changes the room's.
bool g_HostForm = false;
std::string g_PendingJoin; // the room code a Yes in the popup joins
std::string g_PendingJoinName; // and its name

std::vector<ShellScreenRow> Rows(Screen screen)
{
    std::vector<ShellScreenRow> rows;
    for (const RowDef& r : kRowDefs)
        if (r.screen == screen)
            rows.push_back({ r.name, r.text, r.button });
    return rows;
}

// The room's name by default: the player's ("MITORI'S ROOM"); [Online] RoomName once the host has named a room.
std::string DefaultRoomName()
{
    return Tf("{0}'S ROOM", { net::OnlinePlayerName() }); // (plain ASCII in every language: the keyboard's letters)
}

std::string SavedRoomName()
{
    wchar_t name[64] = L"";
    GetPrivateProfileStringW(L"Online", L"RoomName", L"", name, 64, SettingsIni().c_str());
    std::string out;
    for (const wchar_t* c = name; *c && out.size() < 23; ++c)
        if (*c >= 0x20 && *c < 0x7F)
            out += char(*c);
    while (!out.empty() && out.back() == ' ')
        out.pop_back();
    return out.empty() ? DefaultRoomName() : out;
}

// The host's room named (never empty: the default name then), and the name kept for the next rooms.
void SetRoomName(const std::string& typed)
{
    std::string name = typed;
    while (!name.empty() && name.back() == ' ')
        name.pop_back();
    while (!name.empty() && name.front() == ' ')
        name.erase(name.begin());
    const bool custom = !name.empty() && name != DefaultRoomName();
    WritePrivateProfileStringW(L"Online", L"RoomName", custom ? std::wstring(name.begin(), name.end()).c_str() : nullptr,
        SettingsIni().c_str());
    if (!custom)
        name = DefaultRoomName();
    net::OnlineRoomSettings room = net::OnlineStatus().room;
    strncpy_s(room.name, name.c_str(), _TRUNCATE);
    net::SetOnlineRoom(room);
}

// The other settings, kept in [Online] for the next rooms, and taken back as Host Game opens.
void KeepRoomSettings(const net::OnlineRoomSettings& room)
{
    const std::wstring ini = SettingsIni();
    const struct { const wchar_t* key; int value; } values[] = { { L"PublicRoom", room.open }, { L"RoomMode", room.mode },
        { L"RoomArena", room.arena }, { L"RoomRounds", room.rounds }, { L"RoomTime", room.time },
        { L"RoomRematch", room.rematch } };
    for (const auto& v : values)
        WritePrivateProfileStringW(L"Online", v.key, std::to_wstring(v.value).c_str(), ini.c_str());
}

constexpr uint8_t kRoundChoices[] = { 1, 2, 3, 5 };
constexpr uint8_t kTimeChoices[] = { 0, 99, 60, 30 }; // seconds (0: none)

void OpenHostForm()
{
    const std::wstring ini = SettingsIni();
    const auto kept = [&](const wchar_t* key, int none) {
        return int(GetPrivateProfileIntW(L"Online", key, none, ini.c_str()));
    };
    net::OnlineRoomSettings room;
    room.open = kept(L"PublicRoom", 0) ? 1 : 0;
    room.mode = kept(L"RoomMode", 0) == 1 ? 1 : 0;
    room.arena = uint8_t(std::clamp(kept(L"RoomArena", 0), 0, 3));
    const int rounds = kept(L"RoomRounds", room.rounds), time = kept(L"RoomTime", 0);
    if (std::find(std::begin(kRoundChoices), std::end(kRoundChoices), rounds) != std::end(kRoundChoices))
        room.rounds = uint8_t(rounds);
    if (std::find(std::begin(kTimeChoices), std::end(kTimeChoices), time) != std::end(kTimeChoices))
        room.time = uint8_t(time);
    room.rematch = kept(L"RoomRematch", 0) ? 1 : 0;
    strncpy_s(room.name, SavedRoomName().c_str(), _TRUNCATE);
    net::SetOnlineRoom(room);
    g_HostForm = true;
}

// A value row's text id (its value, as the control's On text).
std::string ValueId(int row)
{
    std::string id = std::string("IDS_PORT_V_") + kRowDefs[row].name;
    for (char& c : id)
        if (c >= 'a' && c <= 'z')
            c = char(c - 'a' + 'A');
    return id;
}

bool Idle(const net::OnlineStatusInfo& s)
{
    return s.phase == net::OnlinePhase::Off || s.phase == net::OnlinePhase::Ended;
}

// The room's players' table (the rows' texts, and what PlayerRowExtras draws over them): whether the player is there,
// their Ready, and for the other player the connection's time (-1: none).
struct PlayerRow {
    bool present = false;
    bool local = false; // this PC's player
    bool ready = false;
    int pingMs = -1;
};
PlayerRow g_PlayerRows[2];
const std::string kBoxRoom = "   "; // room in the names for the picture before them (the box)
constexpr int kQualityBars = 5;

// The connection's quality as bars lit (of five).
int QualityBars(int pingMs)
{
    return pingMs < 0 ? 0 : pingMs < 30 ? 5 : pingMs < 60 ? 4 : pingMs < 100 ? 3 : pingMs < 160 ? 2 : 1;
}

std::string g_CodeShown = "-"; // the room code as its row shows it

void UpdateTexts()
{
    const net::OnlineStatusInfo s = net::OnlineStatus();
    // online: the status line
    std::string status;
    switch (s.phase) {
    case net::OnlinePhase::Off: status = g_Note.empty() ? "NOT CONNECTED" : g_Note; break;
    case net::OnlinePhase::Opening: status = "OPENING A ROOM..."; break;
    case net::OnlinePhase::Waiting: status = "IN YOUR ROOM"; break;
    case net::OnlinePhase::Connecting: status = "CALLING THE HOST..."; break;
    case net::OnlinePhase::Preparing: case net::OnlinePhase::Starting: status = "JOINING..."; break;
    case net::OnlinePhase::Playing: status = "IN A ROOM"; break;
    case net::OnlinePhase::Ended: status = g_Note.empty() ? (s.lost ? Shorten(s.message, 40) : "NOT CONNECTED") : g_Note; break;
    }
    SetMenuText(ValueId(kStatus).c_str(), Wide(Shorten(status, 40)));
    SetMenuText(ValueId(kName).c_str(), Wide(net::OnlinePlayerName()));
    // the room
    SetMenuText(ValueId(kMode).c_str(), s.room.mode == 1 ? Tw("Cooperative") : Tw("Versus"));
    SetMenuText(ValueId(kGameMode).c_str(), s.room.mode == 1 ? Tw("Cooperative") : Tw("Versus"));
    SetMenuText("IDS_PORT_SETTINGS_TITLE", g_HostForm ? Tw("Host Game") : Tw("Room Settings"));
    SetMenuText(ValueId(kRounds).c_str(), Wide(std::to_string(s.room.rounds)));
    static const char* const kArenaTexts[] = { N_("Host picks"), N_("Random"), N_("Loser picks"), N_("Winner picks") };
    SetMenuText(ValueId(kArena).c_str(), Tw(kArenaTexts[s.room.arena < std::size(kArenaTexts) ? s.room.arena : 0]));
    SetMenuText(ValueId(kRematch).c_str(), s.room.rematch ? Tw("On") : Tw("Off"));
    SetMenuText(ValueId(kPublic).c_str(), s.room.open ? Tw("Public") : Tw("Private"));
    if (!Idle(s) && s.room.name[0])
        SetMenuText("IDS_PORT_ROOM_TITLE", Wide(Shorten(s.room.name, 24)));
    else
        SetMenuText("IDS_PORT_ROOM_TITLE", Tw("Room"));
    SetMenuText(ValueId(kRoomName).c_str(), Wide(Shorten(s.room.name[0] ? std::string(s.room.name) : DefaultRoomName(), 22)));
    SetMenuText(ValueId(kTime).c_str(), s.room.time ? Wide(Tf("{0} seconds", { std::to_string(s.room.time) })) : Tw("None"));
    SetMenuText("IDS_PORT_LEGEND_READY", s.localReady ? Tw("Not Ready") : Tw("Ready"));
    // Public Rooms (its rows are drawn as a table: PublicRow)
    TakePublicRooms();
    const std::string me = Shorten(s.localName.empty() ? net::OnlinePlayerName() : s.localName, 15);
    const std::string other = Shorten(s.remoteName, 15);
    // the players' table under the menu: each player's Ready (the game's box, left of the name: PlayerRowExtras) and
    // name, the other player's connection (its bars, then its time)
    PlayerRow& r1 = g_PlayerRows[0];
    PlayerRow& r2 = g_PlayerRows[1];
    r1 = r2 = PlayerRow();
    if (s.host) {
        r1 = { true, true, s.localReady, -1 };
        r2 = { s.guestHere, false, s.remoteReady, s.guestHere ? s.pingMs : -1 };
    } else {
        r1 = { !other.empty(), false, s.remoteReady, other.empty() ? -1 : s.pingMs };
        r2 = { true, true, s.localReady, -1 };
    }
    const auto name = [](const PlayerRow& r, const std::string& n) { return r.present ? kBoxRoom + n : n; };
    const std::string n1 = name(r1, s.host ? me : other.empty() ? "..." : other);
    const std::string n2 = name(r2, s.host ? (s.guestHere ? other : std::string(T("Waiting for a player..."))) : me);
    SetMenuText(kRowDefs[kPlayer1].text, Wide(n1));
    SetMenuText(ValueId(kPlayer1).c_str(), L"");
    SetMenuText(kRowDefs[kPlayer2].text, Wide(n2));
    SetMenuText(ValueId(kPlayer2).c_str(), L"");
    SetMenuText(kRowDefs[kGap].text, L"");
    SetMenuText(ValueId(kGap).c_str(), L"");
    std::string code = "-";
    if (s.host && !s.roomCode.empty() && !Idle(s))
        code = s.roomCode;
    else if (!s.host && !g_Typed.empty())
        code = g_Typed;
    if (s.host && s.phase == net::OnlinePhase::Waiting && !s.roomCode.empty() && g_Copied != s.roomCode &&
        CopyToClipboard(s.roomCode)) { // the host's code goes to the clipboard as soon as there is one
        g_Copied = s.roomCode;
        g_CopiedAt = GetTickCount64();
        LOG_INFO("Online menu: room code %s copied to the clipboard", s.roomCode.c_str());
    }
    g_CodeShown = code; // drawn larger than the other values (RoomCodeValue)
    SetMenuText(ValueId(kCode).c_str(), L"");
}

// A row shown in the room's game mode: Arena, Rounds to Win, Time Limit and Auto Rematch are Versus's alone.
bool VersusRow(int row)
{
    return (row != kArena && row != kRounds && row != kTime && row != kRematch) || net::OnlineStatus().room.mode == 0;
}

// Rows that cannot be chosen now: skipped by the cursor and dimmed (rows that only tell are never chosen either).
bool RowDisabled(int row)
{
    const net::OnlineStatusInfo s = net::OnlineStatus();
    const bool idle = Idle(s);
    switch (row) {
    case kHost: case kJoin: return !idle;
    case kSettings: return false;
    case kStatus: return true;
    case kName: return !idle;
    case kMode: return true; // it tells (chosen in Room Settings)
    case kRoomName: case kPublic: case kGameMode: case kArena: case kRounds: case kTime: case kRematch:
        return !(idle ? g_HostForm : s.host) || !VersusRow(row); // the host's alone, before and in the room
    case kCreate: return !(g_HostForm && idle);
    case kRoomSettings: return !s.host || idle; // the host's alone (greyed for the guest)
    case kPlayer1: case kPlayer2: case kGap: return true;
    case kCode: return !(s.host && !idle && !s.roomCode.empty());
    case kPubStatus: return true;
    default:
        if (row >= kPub0 && row <= kPubLast)
            return !RoomOfRow(row);
        return false;
    }
}

// Rows shown dimmed: the disabled ones, but not the rows that only tell.
bool RowDimmed(int row)
{
    return RowDisabled(row) && row != kStatus && row != kPlayer1 && row != kPlayer2 && row != kGap && row != kMode &&
        row != kPubStatus;
}

static GAME_VA(kMakeOnOff, 0x002D9690); // SettingsScreenOnOffControl
static GAME_VA(kOnOffVtable, 0x005D7000);
static GAME_VA(kMakeButton, 0x002D93F0); // SettingsScreenButton
static GAME_VA(kButtonVtable, 0x005D6E10);
static GAME_VA(kItemEvent, 0x002C62D0); // an item's events (B goes back)
static GAME_VA(kProfiles, 0x007E8F24);
static GAME_VA(kShellObject, 0x007F637C);
static GAME_VA(kCurrentProfile, 0x0024CC50);
constexpr int kVtableSlots = 32;
constexpr int kChosen = 0x23, kLeft = 0x1F, kRight = 0x20, kUp = 0x21, kDown = 0x22, kB = 0x26;
using DrawFn = char(__fastcall*)(uint8_t*, void*, uint32_t);
using ItemEventFn = char(__fastcall*)(uint8_t*, void*, int, int);
uint32_t g_ValueVtable[kVtableSlots], g_ButtonVtable[kVtableSlots], g_KeyboardVtable[kVtableSlots];
DrawFn g_OnOffDraw = nullptr;
ItemEventFn g_OnOffEvent = nullptr, g_ButtonEvent = nullptr;

int RowOf(uint8_t* handler)
{
    const uint8_t* item = *reinterpret_cast<uint8_t**>(handler + 8);
    if (!item)
        return -1;
    const uint32_t key = *reinterpret_cast<const uint32_t*>(item + 4);
    for (int i = 0; i < kRowCount; ++i)
        if (key == MenuKey(kRowDefs[i].name))
            return i;
    return -1;
}

// The cursor's way through the rows that can be chosen: each row's up and down neighbours (the item's +0x18 and
// +0x1C, the keys of their names) set as it draws, past the disabled ones (on its own screen).
void LinkRow(uint8_t* handler, int row)
{
    uint32_t* item = *reinterpret_cast<uint32_t**>(handler + 8);
    if (!item)
        return;
    std::vector<int> mine;
    for (int i = 0; i < kRowCount; ++i)
        if (kRowDefs[i].screen == kRowDefs[row].screen)
            mine.push_back(i);
    const int n = int(mine.size());
    const int at = int(std::find(mine.begin(), mine.end(), row) - mine.begin());
    const auto next = [&](int step) {
        for (int i = 1; i <= n; ++i) {
            const int r = mine[size_t(((at + step * i) % n + n) % n)];
            if (!RowDisabled(r))
                return r;
        }
        return row;
    };
    item[0x18 / 4] = MenuKey(kRowDefs[next(-1)].name);
    item[0x1C / 4] = MenuKey(kRowDefs[next(1)].name);
}

// A draw with the item dimmed (its colour, item +0x94 RGBA, as the main menu dims its own: alpha 0x69).
template <typename Draw>
char DrawDimmed(uint8_t* handler, bool dim, Draw draw)
{
    uint8_t* item = *reinterpret_cast<uint8_t**>(handler + 8);
    if (!dim || !item)
        return draw();
    uint8_t saved[4];
    std::memcpy(saved, item + 0x94, 4);
    for (int i = 0; i < 3; ++i)
        item[0x94 + i] = uint8_t(saved[i] * 45 / 100);
    item[0x97] = uint8_t(std::min<int>(saved[3], 0x69));
    const char result = draw();
    std::memcpy(item + 0x94, saved, 4);
    return result;
}

// A row that cannot be chosen never shows the cursor (the screen's first focus, the guest's room, a list without
// rooms), but keeps the focus: its events still come. Its handler's focus mark (+0x18: 1 from its slot 5 on focus, 0
// from slot 7) is what its text and its bar (its child, BlueBars: 0x2C4C50, 0x2C9240 read the row's) are drawn by: off
// while the row is disabled, back once it can be chosen, unless the focus went elsewhere meanwhile. The glow behind
// the row is the screen's own item (GlowingBar, 0x2C7FF0), which asks the focused row's slot 13 whether to show.
using BlurFn = void(__fastcall*)(uint8_t*, void*);
using GlowFn = char(__fastcall*)(uint8_t*, void*);
constexpr int kBlurSlot = 7, kGlowSlot = 13;
BlurFn g_RowBlur = nullptr;
GlowFn g_RowGlow = nullptr;
uint8_t* g_FocusHidden = nullptr; // the handler with the focus whose mark is off, or null

void __fastcall RowBlur(uint8_t* handler, void*)
{
    if (handler == g_FocusHidden)
        g_FocusHidden = nullptr;
    g_RowBlur(handler, nullptr);
}

char __fastcall RowGlow(uint8_t* handler, void*)
{
    const int row = RowOf(handler);
    return row >= 0 && RowDisabled(row) ? 0 : g_RowGlow(handler, nullptr);
}

void MarkFocus(uint8_t* handler, int row)
{
    if (RowDisabled(row)) {
        if (handler[0x18])
            g_FocusHidden = handler;
        handler[0x18] = 0;
    } else if (handler == g_FocusHidden) {
        handler[0x18] = 1;
        g_FocusHidden = nullptr;
    }
}

// A row's label as its text is now: an item takes its label once, as its screen comes ([item+0x44]: the length, then
// the characters); the rows whose label changes (the players' names, the public rooms') are drawn with the port's
// text buffer in its place, their own given back after.
template <typename Draw>
char DrawLabelled(uint8_t* handler, int row, Draw draw)
{
    uint8_t* item = *reinterpret_cast<uint8_t**>(handler + 8);
    const wchar_t* text = MenuTextBuffer(kRowDefs[row].text);
    if (!item || !text)
        return draw();
    const void* own = *reinterpret_cast<const void**>(item + 0x44);
    *reinterpret_cast<const void**>(item + 0x44) = text;
    const char result = draw();
    *reinterpret_cast<const void**>(item + 0x44) = own;
    return result;
}

// The room's title as its name: the screen's "title" item pointed at the port's text (its buffers are never freed).
void TitleAsRoomName(uint8_t* handler)
{
    __try {
        const uint8_t* item = *reinterpret_cast<uint8_t* const*>(handler + 8);
        uint8_t* items = item ? *reinterpret_cast<uint8_t* const*>(item + 0x24) : nullptr;
        uint8_t* title = items ? reinterpret_cast<uint8_t*(__fastcall*)(uint8_t*, void*, const char*)>(
            uintptr_t(kFindItem))(items, nullptr, "title") : nullptr;
        const wchar_t* text = MenuTextBuffer("IDS_PORT_ROOM_TITLE");
        if (title && text)
            *reinterpret_cast<const void**>(title + 0x44) = text;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// Rows of a screen out of sight (and their veils), as if it had fewer: each item put below the screen (+0xE6: y in 1/32
// pixels; its children, the rows' bars, placed from it) and see-through (+0x97: its colour's alpha), both given back
// once it is shown again.
struct HiddenItem {
    uint8_t* item = nullptr;
    int16_t y = 0;
    bool hidden = false; // put away by the port (its place and alpha its own again once shown)
    float moved = 0;     // shown that much lower than its place
};
constexpr int kSettingsItems = 16, kPublicItems = 32;
HiddenItem g_HiddenItems[49]; // 6-13 the selects' prompts (SelectPrompts), 14 the keyboard's Paste, 16-25 Room
                              // Settings' rows (PlaceSettingsRows), 32-48 Public Rooms' (PlacePublicRows)

void ShowItem(uint8_t* handler, int slot, const char* name, bool shown, float by = 0)
{
    __try {
        const uint8_t* own = *reinterpret_cast<uint8_t* const*>(handler + 8);
        uint8_t* items = own ? *reinterpret_cast<uint8_t* const*>(own + 0x24) : nullptr;
        uint8_t* item = items ? reinterpret_cast<uint8_t*(__fastcall*)(uint8_t*, void*, const char*)>(
            uintptr_t(kFindItem))(items, nullptr, name) : nullptr;
        if (!item)
            return;
        HiddenItem& h = g_HiddenItems[slot];
        if (h.item != item) { // this screen's item (the screen made again): as the game has it
            h.item = item;
            h.hidden = false;
            h.moved = 0;
        }
        if (!h.hidden && h.moved == 0) {
            h.y = *reinterpret_cast<int16_t*>(item + 0xE6);
            if (h.y == 0) // (a row in its screen's first frame: its place is only where it is drawn yet)
                h.y = *reinterpret_cast<int16_t*>(item + 0x5E);
        }
        if (!shown) {
            h.hidden = true;
            h.moved = 0;
            *reinterpret_cast<int16_t*>(item + 0xE6) = int16_t(h.y + 1000 * 32 > 32767 ? 32767 : h.y + 1000 * 32);
            item[0x97] = 0;
        } else if (h.hidden || h.moved != by) { // back as it was (the menus' items are opaque once their screen is in)
            *reinterpret_cast<int16_t*>(item + 0xE6) = int16_t(h.y + int(by * 32));
            if (h.moved != by) // (where it is drawn now: its own copy)
                *reinterpret_cast<int16_t*>(item + 0x5E) = int16_t(h.y + int(by * 32));
            if (h.hidden)
                item[0x97] = 0xFF;
            h.hidden = false;
            h.moved = by;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// Room Settings: in another mode than Versus without its Versus rows, Create Room (Host Game's alone) in
// their place.
void PlaceSettingsRows(uint8_t* handler)
{
    const bool versus = net::OnlineStatus().room.mode == 0;
    static const char* const kVersusItems[8] = { "roomarena", "roomrounds", "roomtime", "roomrematch", "mvolumeveil",
        "evolumeveil", "dvolumeveil", "difficultyveil" };
    for (int i = 0; i < 8; ++i)
        ShowItem(handler, kSettingsItems + i, kVersusItems[i], versus);
    const float by = versus ? 0.0f : -4 * kRowStep;
    ShowItem(handler, kSettingsItems + 8, "roomcreate", g_HostForm, by);
    ShowItem(handler, kSettingsItems + 9, "codesveil", g_HostForm, by);
}

// Public Rooms: the rows without a room out of sight.
void PlacePublicRows(uint8_t* handler)
{
    static const char* const kVeils[kPubRows] = { "vibrationveil", "subtitlesveil", "mvolumeveil", "evolumeveil",
        "dvolumeveil", "difficultyveil", "codesveil", "restoreveil" };
    for (int i = 0; i < kPubRows; ++i) {
        const bool shown = RoomOfRow(kPub0 + i) != nullptr;
        ShowItem(handler, kPublicItems + i, kRowDefs[kPub0 + i].name, shown);
        ShowItem(handler, kPublicItems + kPubRows + i, kVeils[i], shown);
    }
    ShowItem(handler, kPublicItems + 2 * kPubRows, "controllerveil", !g_PubRooms.empty()); // the header's
}

// --- The room's pictures --------------------------------------------------------------------------------------------
// The game's own: the pause screen's objective boxes (interfc\front_end\s_pause_obj_off, _on: a hollow box, a filled
// one; in the levels' PAKs, not the menus') for the players' Ready, and the menus' row stroke (s_main_bar_off, a
// glowing blue bar) for the connection's bars. Each is copied from the disc's PAKs to cache\online and loaded through
// the game's texture interface from there (a disc path of the port's own, interfc\port_online\<name>, as the
// prompts' key caps), then drawn with the interface's quad (slot 5: as a ButtonIcon draws its icon, 0x2C4DB0: the
// corners in the menus' 640 x 480, the picture, its colour as four floats (alpha first), then 0, 1, 0, 0, 1.0, 1.0, 0).
enum Picture { kBoxOff, kBoxOn, kBar, kPictureCount };
constexpr const char* kPictureNames[kPictureCount] = { "s_pause_obj_off", "s_pause_obj_on", "s_main_bar_off" };
void* g_Pictures[kPictureCount] = {};
bool g_PicturesTried[kPictureCount] = {};
static GAME_VA(kMenuGraphics, 0x0068D9A0); // [+0x4C]: the texture interface the menus draw with (vtable 0x561A30)
constexpr int kQuadSlot = 5;

void* RoomPicture(Picture which)
{
    if (g_PicturesTried[which])
        return g_Pictures[which];
    g_PicturesTried[which] = true;
    const std::string name = kPictureNames[which];
    std::vector<uint8_t> stx;
    if (!ReadDiscResource("interfc\\front_end\\" + name + ".stx", stx) || stx.size() < 0x40 ||
        std::memcmp(stx.data(), "STX", 3) != 0) {
        LOG_WARN("Online menu: the picture %s is not on the disc", name.c_str());
        return nullptr;
    }
    const std::wstring folder = kernel::CachePath() + L"\\online";
    CreateDirectoryW(folder.c_str(), nullptr);
    const std::wstring file = folder + L"\\" + std::wstring(name.begin(), name.end()) + L".stx";
    HANDLE h = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        LOG_WARN("Online menu: %ls could not be written", file.c_str());
        return nullptr;
    }
    DWORD written = 0;
    WriteFile(h, stx.data(), DWORD(stx.size()), &written, nullptr);
    CloseHandle(h);
    if (written != stx.size())
        return nullptr;
    kernel::SetDiscFileOverride("\\interfc\\port_online\\" + name + ".stx", file);
    g_Pictures[which] = LoadPictureFile(("interfc\\port_online\\" + name).c_str());
    LOG_INFO("Online menu: the picture %s %s", name.c_str(), g_Pictures[which] ? "loaded" : "did not load");
    return g_Pictures[which];
}

// A picture over the corners (x0, y0)-(x1, y1) of the menus' 640 x 480, in white times `light` (1: as it is), `alpha`.
void DrawHandle(void* picture, float x0, float y0, float x1, float y1, float light, float alpha)
{
    if (!picture)
        return;
    __try {
        uint8_t* graphics = *reinterpret_cast<uint8_t**>(uintptr_t(kMenuGraphics));
        void* api = graphics ? *reinterpret_cast<void**>(graphics + 0x4C) : nullptr;
        if (!api)
            return;
        using QuadFn = uint32_t(__fastcall*)(void*, void*, const float*, const float*, void*, float, float, float, float,
            uint32_t, uint32_t, uint32_t, uint32_t, float, float, uint32_t);
        const auto quad = reinterpret_cast<QuadFn>((*reinterpret_cast<void* const* const*>(api))[kQuadSlot]);
        const float topLeft[2] = { x0, y0 }, bottomRight[2] = { x1, y1 };
        quad(api, nullptr, topLeft, bottomRight, picture, alpha, light, light, light, 0, 1, 0, 0, 1.0f, 1.0f, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void DrawPicture(Picture which, float x0, float y0, float x1, float y1, float light, float alpha)
{
    DrawHandle(RoomPicture(which), x0, y0, x1, y1, light, alpha);
}

// An item's place in the menus' 640 x 480 (+0xE4, +0xE6: x and y in 1/32 pixels).
bool ItemPlace(uint8_t* handler, float& x, float& y)
{
    __try {
        const uint8_t* item = *reinterpret_cast<uint8_t* const*>(handler + 8);
        if (!item)
            return false;
        x = float(*reinterpret_cast<const int16_t*>(item + 0xE4)) / 32.0f;
        y = float(*reinterpret_cast<const int16_t*>(item + 0xE6)) / 32.0f;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// --- Text of the port's own on the screens ----------------------------------------------------------------------------
// The menus' own text, anywhere: as the settings controls draw their value (0x2D8D70's end: 0xA7640, cdecl (font 1, x,
// y, the characters, their colour ARGB, the scale across, down), in the menus' 640 x 480); its width (0xA77D0, cdecl (font,
// the characters, the scale)). Drawn from a row's draw, it is under the popups and fades with the row (its alpha).
static GAME_VA(kDrawText, 0x000A7640);
static GAME_VA(kTextWidth, 0x000A77D0);
constexpr uint32_t kTextWhite = 0xFFFFFFFF, kTextFocus = 0xFFFFE19A, kTextBlue = 0xFF99BFF3, kTextGrey = 0xFF6C82AE;
constexpr float kCellScale = 0.82f, kHelpScale = 0.78f;
constexpr float kLabelColumn = 106.0f, kRightEdge = 572.0f; // the rows' labels, and where the footer's prompts end

float TextWidthRaw(const wchar_t* text, float scale)
{
    __try {
        return reinterpret_cast<float(__cdecl*)(int, const wchar_t*, float)>(uintptr_t(kTextWidth))(1, text, scale);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

void DrawTextRaw(uint8_t* handler, float x, float y, const wchar_t* text, uint32_t colour, float scale)
{
    __try {
        const uint8_t* item = *reinterpret_cast<uint8_t* const*>(handler + 8);
        const uint32_t faded = (colour & 0xFFFFFF) | (item ? uint32_t(item[0x97]) << 24 : 0xFF000000);
        reinterpret_cast<void(__cdecl*)(int, float, float, const wchar_t*, const uint32_t*, float, float)>(
            uintptr_t(kDrawText))(1, x, y, text, &faded, scale, scale);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

float TextWidth(const std::string& text, float scale)
{
    return TextWidthRaw(Wide(text).c_str(), scale);
}

void MenuTextAt(uint8_t* handler, float x, float y, const std::string& text, uint32_t colour, float scale)
{
    DrawTextRaw(handler, x, y, Wide(text).c_str(), colour, scale);
}

// A text cut to a column's width ("..." for the rest).
std::string FitText(std::string text, float width, float scale)
{
    if (TextWidth(text, scale) <= width)
        return text;
    while (!text.empty() && TextWidth(text + "...", scale) > width) {
        while (text.size() > 1 && (uint8_t(text.back()) & 0xC0) == 0x80) // (a whole character: UTF-8)
            text.pop_back();
        text.pop_back();
    }
    while (!text.empty() && text.back() == ' ')
        text.pop_back();
    return text + "...";
}

// A line under a screen's rows (`line` 0 or 1; less than 1: closer to the first), after its `rows` rows.
void HelpLine(uint8_t* handler, int rows, float line, const std::string& text, uint32_t colour = kTextBlue)
{
    MenuTextAt(handler, kLabelColumn, 138.0f + kRowStep * float(rows) + 8.0f + 20.0f * line,
        FitText(text, kRightEdge - kLabelColumn, kHelpScale), colour, kHelpScale);
}

const char* ArenaHelp(const net::OnlineRoomSettings& room)
{
    static const char* const kTexts[] = { N_("The host picks the arena."), N_("Random arena."),
        N_("The loser picks the next arena."), N_("The winner picks the next arena.") };
    return T(kTexts[room.arena < 4 ? room.arena : 0]);
}

// What the row under the cursor is for (Room Settings, Online Settings).
std::string RowHelp(int row)
{
    const net::OnlineRoomSettings room = net::OnlineStatus().room;
    switch (row) {
    case kName: return T("The name the other players see.");
    case kRoomName: return T("The name the players see in Public Rooms.");
    case kPublic: return room.open ? T("Listed in Public Rooms: anyone can join.") :
        T("Only players with the room code can join.");
    case kGameMode: return room.mode ? T("The game's co-op missions, together.") : T("Duels between the two players.");
    case kArena: return ArenaHelp(room);
    case kRounds: return T("The rounds a player needs to win a match.");
    case kTime: return room.time ? T("Time out: the fighter with more health wins the round.") :
        T("A round lasts until a fighter falls.");
    case kRematch: return room.rematch ? T("After a match: the fighters' select again.") :
        T("After a match: back to the room.");
    case kCreate: return T("Opens the room and gives you its code.");
    default: return {};
    }
}

bool Focused(uint8_t* handler)
{
    return handler[0x18] != 0;
}

// The arrows around the value Left and Right change, on the row under the cursor.
constexpr float kValueColumn = 312.0f; // the rows' values, from the screen's left (the Settings screen's)
void ValueArrows(uint8_t* handler, int row)
{
    float x, y;
    const wchar_t* text = MenuTextBuffer(ValueId(row).c_str());
    if (!text || !ItemPlace(handler, x, y))
        return;
    MenuTextAt(handler, kValueColumn - 16.0f, y, "<", kTextFocus, 1.0f);
    MenuTextAt(handler, kValueColumn + TextWidthRaw(text + 1, 1.0f) + 7.0f, y, ">", kTextFocus, 1.0f);
}

// Public Rooms' table: its header (the status row), its rows, and a line on the room under the cursor.
constexpr float kPubColumns[] = { 106.0f, 306.0f, 428.0f, 500.0f }; // the room, its host, its mode, its state
constexpr float kPubGap = 8.0f, kCellDown = 2.0f;                  // (the smaller text on the rows' middle)

std::string RoomHelp(const net::PublicRoom& r)
{
    if (RoomFull(r))
        return T("This room is full.");
    if (r.mode == "COOPERATIVE")
        return std::string(T("Co-op missions.")) + " " + T("The host picks the mission.");
    static const char* const kSettings[] = { "HOST PICKS", "RANDOM", "LOSER PICKS", "WINNER PICKS" };
    net::OnlineRoomSettings room;
    for (uint8_t i = 0; i < 4; ++i)
        if (r.arena == kSettings[i]) {
            room.arena = i;
            return std::string(T("Versus duels.")) + " " + ArenaHelp(room);
        }
    return std::string(T("Versus duels.")) + " " + Tf("Arena: {0}.", { r.arena }); // (an arena played)
}

void PublicHeader(uint8_t* handler)
{
    float x, y;
    if (!ItemPlace(handler, x, y))
        return;
    const int count = int(g_PubRooms.size());
    if (!count) { // no room to show: why, and what to do then
        const bool searching = g_PubStatus == "SEARCHING...", down = !g_PubStatus.empty() && !searching;
        MenuTextAt(handler, kLabelColumn, y + 24.0f, searching ? T("Searching for rooms...") : down ?
            T("The room list cannot be reached.") : T("No public rooms right now."), kTextWhite, 1.0f);
        if (!searching)
            MenuTextAt(handler, kLabelColumn, y + 50.0f, down ? T("Join Game still works with a friend's room code.") :
                T("Open yours with Host Game, or join a friend with their code."), kTextBlue, kHelpScale);
        return;
    }
    static const char* const kTitles[] = { N_("Room"), N_("Host"), N_("Mode"), N_("Players") };
    for (int i = 0; i < 4; ++i)
        MenuTextAt(handler, kPubColumns[i], y + kCellDown, T(kTitles[i]), kTextBlue, kCellScale);
    std::string total = count == 1 ? std::string(T("1 room")) : Tf("{0} rooms", { std::to_string(count) });
    if (count > kPubRows)
        total = Tf("{0}-{1} of {2} rooms", { std::to_string(g_PubOffset + 1),
            std::to_string(std::min(count, g_PubOffset + kPubRows)), std::to_string(count) });
    if (net::LobbyRefreshing())
        total = T("Refreshing...");
    MenuTextAt(handler, kRightEdge - TextWidth(total, kCellScale), 78.0f, total, kTextBlue, kCellScale);
}

void PublicRow(uint8_t* handler, int row, bool focused)
{
    const net::PublicRoom* r = RoomOfRow(row);
    float x, y;
    if (!r || !ItemPlace(handler, x, y))
        return;
    const bool full = RoomFull(*r);
    // (the mode's short name, its own entry in the languages: the settings' "Versus" is too long here in some)
    const std::string players = std::to_string(r->players), slots = std::to_string(r->slots);
    const std::string cells[] = { r->name, r->host,
        r->mode == "COOPERATIVE" ? T("CO-OP") : r->mode == "VERSUS" ? T("VERSUS") : r->mode,
        full ? Tf("{0}/{1} Full", { players, slots }) : Tf("{0}/{1} Open", { players, slots }) };
    for (int i = 0; i < 4; ++i) {
        const float width = (i < 3 ? kPubColumns[i + 1] - kPubGap : kRightEdge + 20.0f) - kPubColumns[i];
        MenuTextAt(handler, kPubColumns[i], y + kCellDown, FitText(cells[i], width, kCellScale), full ? kTextGrey :
            focused ? kTextFocus : i == 0 ? kTextWhite : kTextBlue, kCellScale);
    }
    if (focused) {
        HelpLine(handler, 1 + kPubRows, 0, RoomHelp(*r));
        if (!r->version.empty()) // the host's version of HighGround, in white when it is another than this one's
            HelpLine(handler, 1 + kPubRows, 0.7f, // (clear of the footer's edge, under eight rows)
                Tf("Host's version: {0}.", { r->version }), r->version != net::GameVersion() ? kTextWhite : kTextBlue);
    }
}

// The room code: larger than the other values, for a player who reads it out.
void RoomCodeValue(uint8_t* handler)
{
    float x, y;
    const bool copied = g_CopiedAt && GetTickCount64() - g_CopiedAt < 2000;
    if (ItemPlace(handler, x, y))
        MenuTextAt(handler, kValueColumn, y - 3.0f, copied ? T("Copied") : g_CodeShown, RowDisabled(kCode) ? kTextBlue : kTextFocus, 1.25f);
}

// Under the room's rows: what is awaited, and the match as the host set it (the guest has no Room Settings).
void RoomLines(uint8_t* handler)
{
    const net::OnlineStatusInfo s = net::OnlineStatus();
    if (Idle(s))
        return;
    std::string now;
    if (s.phase == net::OnlinePhase::Opening)
        now = std::string(T("Opening the room")) + "...";
    else if (s.host && !s.guestHere)
        now = s.room.open ? T("Listed in Public Rooms. The code works too.") :
            T("Give the code to a friend.");
    else if (s.localReady)
        now = T("You are ready. Waiting for the other player...");
    else
        now = s.remoteReady ? T("The other player is ready. Your turn!") : T("The match starts once both players are ready.");
    HelpLine(handler, 6, 0, now, kTextWhite);
    const std::string rounds = std::to_string(s.room.rounds), time = std::to_string(s.room.time);
    const bool one = s.room.rounds == 1;
    std::string rules;
    if (s.room.time)
        rules = one ? Tf("First to 1 round, {0} s a round.", { time }) : Tf("First to {0}, {1} s a round.", { rounds, time });
    else
        rules = one ? std::string(T("First to 1 round, no time limit.")) : Tf("First to {0}, no time limit.", { rounds });
    HelpLine(handler, 6, 1, s.room.mode == 1 ? std::string(T("The host picks the mission.")) :
        rules + " " + ArenaHelp(s.room));
}

// Over a player's row of the room (its text made room for the box: kBoxRoom): their Ready as the game's box
// left of the name (filled when ready), and for the other player the connection as five bars before its time, those
// it does not reach greyed.
constexpr float kReadyColumn = 440.0f; // the players' table: name, connection (the values' column), Ready
void PlayerRowExtras(uint8_t* handler, int row)
{
    const PlayerRow& r = g_PlayerRows[row == kPlayer1 ? 0 : 1];
    float x, y;
    if (!r.present || !ItemPlace(handler, x, y))
        return;
    static int logged = 0;
    if (logged < 2) {
        ++logged;
        LOG_INFO("Online menu: the players' row %d at %.1f, %.1f", row == kPlayer1 ? 1 : 2, x, y);
    }
    const float box = 22.0f, middle = y + 11.0f;
    DrawPicture(r.ready ? kBoxOn : kBoxOff, x - 3.0f, middle - box / 2, x - 3.0f + box, middle + box / 2, 1.0f, 1.0f);
    MenuTextAt(handler, kReadyColumn, y + kCellDown, r.ready ? T("Ready") : T("Not ready"), r.ready ? kTextFocus : kTextBlue, kCellScale);
    if (r.local)
        MenuTextAt(handler, kValueColumn, y + kCellDown, T("You"), kTextBlue, kCellScale);
    else if (r.pingMs >= 0)
        MenuTextAt(handler, kValueColumn + 36.0f, y + kCellDown, std::to_string(r.pingMs) + " ms", kTextBlue, kCellScale);
    const int lit = QualityBars(r.pingMs);
    if (r.pingMs < 0)
        return;
    // the picture's stroke is its middle sixth across, most of its height: each bar's quad a little wider than its gap
    const float bottom = y + 19.0f;
    for (int i = 0; i < kQualityBars; ++i) {
        const float h = 7.0f + 2.5f * float(i), left = kValueColumn + 5.0f * float(i) - 6.0f;
        const bool on = i < lit;
        DrawPicture(kBar, left, bottom - h * 1.25f, left + 16.0f, bottom + h * 0.08f, on ? 1.0f : 0.35f, on ? 1.0f : 0.55f);
    }
}

uint8_t* CurrentProfile()
{
    uint8_t* profiles = *reinterpret_cast<uint8_t**>(uintptr_t(kProfiles));
    return profiles ? reinterpret_cast<uint8_t*(__fastcall*)(uint8_t*, void*)>(uintptr_t(kCurrentProfile))(profiles, nullptr)
                    : nullptr;
}

// While a screen of ours is up: the session's state takes this PC to the right one (a room once in one, the Online
// screen once it is over).
ULONGLONG g_LastRedirect = 0;
bool LeaveAsked();
void KeepOnRightScreen(int row)
{
    if (LeaveAsked()) // (the room's question is answered first)
        return;
    const net::OnlineStatusInfo s = net::OnlineStatus();
    const Screen screen = kRowDefs[row].screen;
    const bool inRoom = !Idle(s);
    if (inRoom)
        g_HostForm = false;
    if (GetTickCount64() - g_LastRedirect < 1000)
        return;
    if (screen == kOnline && inRoom) {
        g_LastRedirect = GetTickCount64();
        GoToShellScreen(kScreenNames[kRoom]);
    } else if ((screen == kRoom || (screen == kRoomSettingsScreen && !g_HostForm)) && !inRoom) { // the room is over: the main menu (the game's popup when the other left)
        g_LastRedirect = GetTickCount64();
        bool notice = false;
        std::string why;
        if (net::OnlineTakeRehost(notice, why)) // the host whose guest left: the room again, where it is
            OnlineRehost(notice, why);
        else if (s.phase == net::OnlinePhase::Ended && s.lost && !s.matchOn)
            OnlineShowLost(s.message);
        else
            GoToShellScreen(kScreenNames[kOnline]);
    }
}

// --- The game's own popup ----------------------------------------------------------------------------------------------
// The shell's popups are items of a screen (the Settings screen's, which the port's screens copy, has one named
// DefaultPopup: a title, a message, A to close). As the Codes keyboard shows its own (0x2D0930): the popup found by
// name on the screen up (0x2F5A00, thiscall on the shell [0x7F637C] (name, screen 0: the current, 0)), its title
// (0x2E8B80) and message (0x2E99E0) as the string table gives them ([[0x645F7C]+0x38]+0x94, vtable slot 1: (out, id,
// 0)), then shown (its slot 22, +0x58, with the handler that owns it).
static GAME_VA(kFindPopup, 0x002F5A00);
static GAME_VA(kPopupTitle, 0x002E8B80);
static GAME_VA(kPopupMessage, 0x002E99E0);
static GAME_VA(kEngine, 0x00645F7C);
static GAME_VA(kTextToStringFn, 0x00222FA0);
std::string g_RoomNotice; // a notice for the room once it is up again (the host's: its guest went during a match)
bool g_LostPopup = false; // the session ended without this player leaving: the popup at the Online screen

const void* GameText(const char* id)
{
    uint32_t text = 0;
    reinterpret_cast<void*(__cdecl*)(uint32_t*, const char*)>(uintptr_t(kTextToStringFn))(&text, id);
    uint8_t* engine = *reinterpret_cast<uint8_t**>(uintptr_t(kEngine));
    uint8_t* gui = *reinterpret_cast<uint8_t**>(engine + 0x38);
    uint8_t* table = *reinterpret_cast<uint8_t**>(gui + 0x94);
    void* out = nullptr;
    using LookupFn = void**(__fastcall*)(uint8_t*, void*, void**, uint32_t*, int);
    void** got = reinterpret_cast<LookupFn>((*reinterpret_cast<void* const* const*>(table))[1])(table, nullptr, &out,
        &text, 0);
    return got ? *got : nullptr;
}

// The HUD's opacity: its vitals' fade (the in-level HUD's Vitals handlers, vtable 0x5A80A0; their slot 2, 0x25CD10,
// steps a fade each frame: its time +0x10 times its rate +0xC, at most 1, as the alpha of their drawing's colour,
// [handler+4] +0xB), read as the game sets it.
static GAME_VA(kVitalsFadeSlot, 0x005A80A8);
static GAME_VA(kVitalsFade, 0x0025CD10);
using VitalsFadeFn = char(__fastcall*)(uint8_t*, void*, float);
float g_HudAlpha = -1.0f;
ULONGLONG g_HudAlphaAt = 0;

char __fastcall VitalsFade(uint8_t* handler, void*, float seconds)
{
    const char result = reinterpret_cast<VitalsFadeFn>(uintptr_t(kVitalsFade))(handler, nullptr, seconds);
    __try {
        const uint8_t* draw = *reinterpret_cast<uint8_t* const*>(handler + 4);
        if (draw) {
            g_HudAlpha = float(draw[0xB]) / 255.0f;
            g_HudAlphaAt = GetTickCount64();
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return result;
}

float HudItemAlpha()
{
    return g_HudAlpha >= 0 && GetTickCount64() - g_HudAlphaAt < 500 ? g_HudAlpha : -1.0f;
}

// Online play's own part of the game's HUD, drawn by the game: the players' names under their portraits and a duel's
// clock between the health bars, with the game's text drawing, in the very look of the pause menu's rows (its screen,
// interfc\pausescreen: font 1, font_small_white, whose glyphs have their dark edge; white; no shadow; the chosen row
// differs by its bar alone). From the vitals' draw (their handler's slot 3, which does nothing in the game): it shows,
// hides and fades with the health bars. In the menus' 640 x 480 over the whole picture, as the HUD itself.
static GAME_VA(kVitalsDrawSlot, 0x005A80AC);
static GAME_VA(kVitalsDraw, 0x002072F0);
constexpr uint32_t kPauseRowWhite = 0xFFFFFF;

void HudText(float centre, float top, float scale, const std::wstring& text, float alpha)
{
    const uint32_t colour = kPauseRowWhite | uint32_t(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f) << 24;
    __try {
        reinterpret_cast<void(__cdecl*)(int, float, float, const wchar_t*, const uint32_t*, float, float)>(
            uintptr_t(kDrawText))(1, centre, top, text.c_str(), &colour, scale, scale);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// A name in the characters that font has: capitals, with the accents of French, Italian, Spanish and German.
std::wstring HudName(const std::string& name)
{
    std::wstring out;
    for (wchar_t c : Wide(name)) {
        if ((c >= L'a' && c <= L'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7))
            c = wchar_t(c - 0x20);
        switch (c) {
        case 0xC5: out += L'A'; break;
        case 0xC6: out += L"AE"; break;
        case 0xD8: out += L'O'; break;
        case 0xDD: out += L'Y'; break;
        case L'`': out += L'\''; break;
        case 0xD0: case 0xD7: case 0xDE: out += L'?'; break;
        default: out += c < 0x20 || c > 0xDF || (c > 0x7E && c < 0xC0) ? L'?' : c;
        }
    }
    return out;
}

// Cooperative's vote rows (the pause screen's Restart and Quit) are up now.
bool VoteRowsShown();

void DrawOnlineHudText()
{
    const net::OnlineStatusInfo s = net::OnlineStatus();
    const float alpha = GameHudAlpha();
    if (s.phase != net::OnlinePhase::Playing || s.entering || s.leaving || alpha <= 0.01f)
        return;
    const bool duel = BootIsVersusDuel();
    if (!duel && (s.remoteName.empty() || VoteRowsShown()))
        return; // (not over the pause screen's rows)
    if (GamePlayerSlot(0) && (GamePlayerSlot(1) || GamePlayer2())) {
        constexpr float kNameScale = 0.65f, kNameTop = 455.0f, kNameWidth = 114.0f;
        const auto name = [&](float centre, const std::string& text) {
            const std::wstring t = HudName(text).substr(0, size_t(net::kPlayerNameMax));
            const float full = TextWidthRaw(t.c_str(), 1.0f); // (no wider than the portrait's corner)
            const float scale = full * kNameScale > kNameWidth ? kNameWidth / full : kNameScale;
            HudText(centre - full * scale / 2, kNameTop + 12.0f * (kNameScale - scale), scale, t, alpha);
        };
        name(640.0f * 0.118f, s.host ? s.localName : s.remoteName);
        name(640.0f * 0.903f, s.host ? s.remoteName : s.localName);
    }
    if (duel && s.clockTenths >= 0) {
        const std::wstring t = std::to_wstring((s.clockTenths + 9) / 10);
        constexpr float kCentre = 320.0f, kMiddle = 424.0f;
        // In the screen's middle on a wide picture too: it is near the health bars, and would go to the side with them.
        d3d::KeepHudCentred(true);
        HudText(kCentre - TextWidthRaw(t.c_str(), 1.0f) / 2, kMiddle - 12.0f, 1.0f, t, alpha);
        d3d::KeepHudCentred(false);
    }
}

// Each vitals handler (a player's health, the Force...) comes here every frame: the first one draws, another in its
// place once it no longer comes.
void __fastcall VitalsDraw(uint8_t* handler, void*, uint32_t)
{
    static uint8_t* drawer = nullptr;
    static ULONGLONG drawnAt = 0;
    const ULONGLONG now = GetTickCount64();
    if (!net::OnlineActive() || (handler != drawer && now - drawnAt < 200))
        return;
    drawer = handler;
    drawnAt = now;
    DrawOnlineHudText();
}

// A notice's owner (the popup gives its owner's item the focus back as it closes, then calls the owner's slot 8 for A,
// slot 9 for B): a stand-in for the row that showed it, its item that row's, its slots doing nothing but noting the
// popup closed (the rows' own would act: the main menu's slot 8 starts a new game, a settings control's saves). While
// the notice is up, the port's rows give it the events they get (NoticeTakes), so that it closes whatever has the focus.
struct NoticeOwner {
    const uint32_t* vtable;
    uint32_t unused;
    uint8_t* item;
    uint8_t rest[0x240];
};
uint32_t g_NoticeOwnerVtable[kVtableSlots];
NoticeOwner g_NoticeOwner = {};
uint8_t* g_OpenNotice = nullptr;   // the notice up, or null
uint32_t g_OpenNoticeScreen = 0;   // on that screen

void __fastcall NoticeClosed(uint8_t*, void*)
{
    g_OpenNotice = nullptr;
    LOG_INFO("Online menu: the notice closed");
}

uint8_t* NoticeOwnerFor(uint8_t* owner)
{
    if (!g_NoticeOwnerVtable[0]) {
        std::memcpy(g_NoticeOwnerVtable, g_ValueVtable, sizeof g_NoticeOwnerVtable);
        g_NoticeOwnerVtable[8] = g_NoticeOwnerVtable[9] = uint32_t(reinterpret_cast<uintptr_t>(&NoticeClosed));
    }
    g_NoticeOwner.vtable = g_NoticeOwnerVtable;
    g_NoticeOwner.item = owner ? *reinterpret_cast<uint8_t**>(owner + 8) : nullptr;
    return reinterpret_cast<uint8_t*>(&g_NoticeOwner);
}

// Whether a notice of the port's is up: shown on this screen, owned by the stand-in, not closed (the game's restarts
// take it away with their screens: InstallOnlineMenu forgets it).
bool NoticeOpen()
{
    if (!g_OpenNotice)
        return false;
    bool open = LastShellScreen() == g_OpenNoticeScreen;
    __try {
        open = open && *reinterpret_cast<uint8_t**>(g_OpenNotice + 0xA4) == reinterpret_cast<uint8_t*>(&g_NoticeOwner);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        open = false;
    }
    if (!open)
        g_OpenNotice = nullptr;
    return open;
}

// A row's event while a notice is up: the notice's (true: taken).
bool g_NoticeHeld = false; // the notice up has no legend: nothing closes it (the join's: the match's start does)

void LeaveQuestionEvent(int event, int value);

bool NoticeTakes(int event, int value)
{
    if (LeaveAsked()) { // the room's question: the same, with its two answers' left and right
        if (event == kChosen || event == kB || event == kLeft || event == kRight)
            LeaveQuestionEvent(event, value);
        return true;
    }
    if (!NoticeOpen())
        return false;
    if (g_NoticeHeld)
        return true; // (taken: neither A nor B closes it)
    if (event == kChosen || event == kB) {
        __try {
            reinterpret_cast<ItemEventFn>((*reinterpret_cast<void* const* const*>(g_OpenNotice))[4])(g_OpenNotice,
                nullptr, event, value);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            g_OpenNotice = nullptr;
        }
    }
    return true;
}

// The game's DefaultPopup (vtable 0x5D9870) draws its A legend (the button 0x2E6E10, IDS_OK 0x2E9460) while its
// +0x30 is set: `legend` false leaves it out (a notice nothing closes: the join's, taken away by the match's start).
bool ShowPopup(uint8_t* owner, const char* titleId, const char* messageId, const char* name = "DefaultPopup",
    bool legend = true)
{
    // a keyboard (the code screen's) owns its popup as the game's Codes keyboard does; any other owner a stand-in
    const bool keyboard = owner && *reinterpret_cast<uint32_t**>(owner) == g_KeyboardVtable;
    __try {
        uint8_t* shell = *reinterpret_cast<uint8_t**>(uintptr_t(kShellObject));
        if (!shell)
            return false;
        uint8_t* popup = reinterpret_cast<uint8_t*(__fastcall*)(uint8_t*, void*, const char*, void*, int)>(
            uintptr_t(kFindPopup))(shell, nullptr, name, nullptr, 0);
        if (!popup)
            return false;
        reinterpret_cast<void(__fastcall*)(uint8_t*, void*, const void*)>(uintptr_t(kPopupTitle))(popup, nullptr,
            GameText(titleId));
        reinterpret_cast<void(__fastcall*)(uint8_t*, void*, const void*)>(uintptr_t(kPopupMessage))(popup, nullptr,
            GameText(messageId));
        reinterpret_cast<void(__fastcall*)(uint8_t*, void*, uint8_t*)>(
            (*reinterpret_cast<void* const* const*>(popup))[0x58 / 4])(popup, nullptr,
            keyboard ? owner : NoticeOwnerFor(owner));
        if (std::strcmp(name, "DefaultPopup") == 0 || std::strcmp(name, "popup") == 0)
            popup[0x30] = legend ? 1 : 0; // (the same popup shown again: its legend as asked)
        if (!keyboard) {
            g_OpenNotice = popup;
            g_OpenNoticeScreen = LastShellScreen();
            g_NoticeHeld = !legend;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        LOG_WARN("Online menu: the popup could not be shown");
        return false;
    }
}

// A note of the menu's own (a code refused, a room that could not be made) in the game's popup.
bool ShowNotice(uint8_t* owner, const std::string& text, const char* name = "DefaultPopup")
{
    SetMenuText("IDS_PORT_NOTICE_TEXT", Wide(text));
    return ShowPopup(owner, "IDS_PORT_NOTICE_TITLE", "IDS_PORT_NOTICE_TEXT", name);
}

// The game's Yes/No popup (the screen's YesNoPopup item): shown with its slot 27 (+0x6C: (owner, 0)); once closed it
// calls its owner's slot 8 (+0x20) for Yes, slot 9 (+0x24) for No (0x2E6C80). It opens on No (its own choice).
// `shown`: given the popup.
bool ShowYesNo(uint8_t* owner, const char* titleId, const char* messageId, uint8_t** shown = nullptr)
{
    __try {
        uint8_t* shell = *reinterpret_cast<uint8_t**>(uintptr_t(kShellObject));
        uint8_t* popup = shell ? reinterpret_cast<uint8_t*(__fastcall*)(uint8_t*, void*, const char*, void*, int)>(
            uintptr_t(kFindPopup))(shell, nullptr, "YesNoPopup", nullptr, 0) : nullptr;
        if (!popup)
            return false;
        reinterpret_cast<void(__fastcall*)(uint8_t*, void*, uint8_t*, int)>(
            (*reinterpret_cast<void* const* const*>(popup))[0x6C / 4])(popup, nullptr, owner, 0);
        reinterpret_cast<void(__fastcall*)(uint8_t*, void*, const void*)>(uintptr_t(kPopupTitle))(popup, nullptr,
            GameText(titleId));
        reinterpret_cast<void(__fastcall*)(uint8_t*, void*, const void*)>(uintptr_t(kPopupMessage))(popup, nullptr,
            GameText(messageId));
        if (shown)
            *shown = popup;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        LOG_WARN("Online menu: the Yes/No popup could not be shown");
        return false;
    }
}

// Back in a room: the game's Yes/No popup asks first (the host: to close the room, the guest: to leave it). Its owner is
// a stand-in for the row the cursor was on, as a notice's is, for the rows' own answers are for other questions. While
// it is up this player is not ready (no match starts under it), and the guest does not follow the host's screens.
uint32_t g_LeaveOwnerVtable[kVtableSlots];
NoticeOwner g_LeaveOwner = {};
uint8_t* g_LeaveQuestion = nullptr; // the popup while it asks, or null

void LeaveRoom()
{
    const net::OnlineStatusInfo s = net::OnlineStatus();
    g_Note.clear();
    g_CopiedAt = 0;
    LOG_INFO("Online menu: Leave Room");
    net::OnlineLeave(); // in a match the game goes back to its main menu
    if (!s.matchOn)
        GoToShellScreen(kScreenNames[kOnline]);
}

void __fastcall LeaveYes(uint8_t*, void*)
{
    g_LeaveQuestion = nullptr;
    LeaveRoom();
}

void __fastcall LeaveNo(uint8_t*, void*)
{
    g_LeaveQuestion = nullptr;
    LOG_INFO("Online menu: staying in the room");
}

bool LeaveAsked()
{
    if (g_LeaveQuestion && LastShellScreen() != MenuKey(kScreenNames[kRoom]))
        g_LeaveQuestion = nullptr; // (its screen gone, the popup with it)
    return g_LeaveQuestion != nullptr;
}

void LeaveQuestionEvent(int event, int value)
{
    __try {
        reinterpret_cast<ItemEventFn>((*reinterpret_cast<void* const* const*>(g_LeaveQuestion))[4])(g_LeaveQuestion,
            nullptr, event, value);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_LeaveQuestion = nullptr;
    }
}

// False when the popup cannot be shown.
bool AskToLeave(uint8_t* row, bool host)
{
    if (!g_LeaveOwnerVtable[0]) {
        std::memcpy(g_LeaveOwnerVtable, g_ValueVtable, sizeof g_LeaveOwnerVtable);
        g_LeaveOwnerVtable[8] = uint32_t(reinterpret_cast<uintptr_t>(&LeaveYes));
        g_LeaveOwnerVtable[9] = uint32_t(reinterpret_cast<uintptr_t>(&LeaveNo));
    }
    g_LeaveOwner.vtable = g_LeaveOwnerVtable;
    g_LeaveOwner.item = *reinterpret_cast<uint8_t**>(row + 8);
    SetMenuText("IDS_PORT_LEAVE_TITLE", host ? Tw("Close Room") : Tw("Leave Room"));
    SetMenuText("IDS_PORT_LEAVE_TEXT", host ? Tw("Do you really want to close the room?") :
        Tw("Do you really want to leave this room?"));
    if (!ShowYesNo(reinterpret_cast<uint8_t*>(&g_LeaveOwner), "IDS_PORT_LEAVE_TITLE", "IDS_PORT_LEAVE_TEXT", &g_LeaveQuestion))
        return false;
    net::SetOnlineReady(false);
    UpdateTexts();
    LOG_INFO("Online menu: asked whether to %s the room", host ? "close" : "leave");
    return true;
}

// The game's popup over the room while the match is being set up (both games then restart for it, the last picture
// held on screen meanwhile: the HUD): the guest's "Joining" once its join is under way, the host's "<guest> is
// joining" once its guest is in.
enum class KeyboardFor { Code, Name, RoomName };
bool GoToVersusSelect();
bool GoToCoopSelect();
void OpenKeyboard(KeyboardFor what);

bool g_JoinNotice = false;      // the guest: a join just asked (its popup where it was asked: Public Rooms, the code)
bool g_JoinWatch = false;       // and its end watched there (a join that fails: the game's popup says why)
bool g_GuestNoticeShown = false; // the host: its popup shown for this guest
void ShowRoomNotice(uint8_t* handler, const char* popupName = "DefaultPopup")
{
    const net::OnlineStatusInfo s = net::OnlineStatus();
    if (g_JoinWatch && (s.matchOn || s.host)) {
        g_JoinWatch = false;
    } else if (g_JoinWatch && s.phase == net::OnlinePhase::Ended) {
        g_JoinWatch = g_JoinNotice = false;
        LOG_INFO("Online menu: the join failed: %s", s.message.c_str());
        ShowNotice(handler, PlayerReason(s.message, N_("The room could not be joined.")), popupName);
        return;
    }
    const bool settingUp = s.phase == net::OnlinePhase::Connecting || s.phase == net::OnlinePhase::Preparing ||
        s.phase == net::OnlinePhase::Starting;
    if (!s.host && g_JoinNotice && settingUp) {
        g_JoinNotice = false;
        const std::string room = !s.room.name[0] ? g_PendingJoinName : std::string(s.room.name);
        SetMenuText("IDS_PORT_JOINING_TEXT", Wide(room.empty() ? std::string(T("Joining the room")) + "..." :
            Tf("Joining {0}...", { Shorten(room, 24) })));
        ShowPopup(handler, "IDS_PORT_JOINING_TITLE", "IDS_PORT_JOINING_TEXT", popupName, false); // (no A: it waits)
    }
    if (!settingUp && s.phase != net::OnlinePhase::Playing)
        g_JoinNotice = g_JoinNotice && s.phase == net::OnlinePhase::Off; // a join that ended: nothing to say
    if (s.host && s.guestHere && !g_GuestNoticeShown && !LeaveAsked() &&
        (s.phase == net::OnlinePhase::Preparing || s.phase == net::OnlinePhase::Starting)) {
        g_GuestNoticeShown = true;
        SetMenuText("IDS_PORT_JOINING_TEXT", Wide(Tf("{0} is joining your room...",
            { s.remoteName.empty() ? std::string(T("A player")) : Shorten(s.remoteName, 16) })));
        ShowPopup(handler, "IDS_PORT_GUEST_TITLE", "IDS_PORT_JOINING_TEXT");
    }
    if (s.host && (s.phase == net::OnlinePhase::Waiting || Idle(s)))
        g_GuestNoticeShown = false;
}

// The room's footer: Ready's prompt (X: the room's screen has it after Select, ReadyPrompt) says what X does now
// (Ready, or Not Ready once ready): its text item pointed at the port's text, as the title. X itself is read from
// the pad as the room is drawn (a press, not a hold): Ready or not, once both games are in the room.
constexpr int kChosenSound = 1, kReadySound = 0x0B, kRefusedSound = 0x10; // the shell's sounds
constexpr int kSoundSlotAll = 11; // the handlers' slot that plays them
// X's presses on a screen whose footer has it, read as the screen is drawn (one already held as it comes is not one).
struct XButton {
    ULONGLONG seenAt = 0;
    bool held = true;
    bool Pressed()
    {
        input::GamePad pad = {};
        input::ReadLivePad(0, pad);
        const bool down = pad.analog[2] > 0x40 && !NoticeOpen() && !LeaveAsked(); // (not under a notice)
        const ULONGLONG now = GetTickCount64();
        const bool pressed = down && !held && now - seenAt <= 300;
        seenAt = now;
        held = down;
        return pressed;
    }
};
XButton g_ReadyX, g_RefreshX;

// An item of the handler's screen (by name) given the port's text as its label.
void LabelAsText(uint8_t* handler, const char* itemName, const char* textId)
{
    __try {
        const uint8_t* item = *reinterpret_cast<uint8_t* const*>(handler + 8);
        uint8_t* items = item ? *reinterpret_cast<uint8_t* const*>(item + 0x24) : nullptr;
        uint8_t* text = items ? reinterpret_cast<uint8_t*(__fastcall*)(uint8_t*, void*, const char*)>(
            uintptr_t(kFindItem))(items, nullptr, itemName) : nullptr;
        const wchar_t* label = MenuTextBuffer(textId);
        if (text && label)
            *reinterpret_cast<const void**>(text + 0x44) = label;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void HandlerSound(uint8_t* handler, int id)
{
    __try {
        reinterpret_cast<void(__fastcall*)(uint8_t*, void*, int)>(
            (*reinterpret_cast<void* const* const*>(handler))[kSoundSlotAll])(handler, nullptr, id);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void ReadyLegend(uint8_t* handler)
{
    LabelAsText(handler, "readytext", "IDS_PORT_LEGEND_READY");
    if (!g_ReadyX.Pressed())
        return;
    const net::OnlineStatusInfo s = net::OnlineStatus();
    const bool live = s.matchOn && s.phase == net::OnlinePhase::Playing;
    if (live) {
        net::SetOnlineReady(!s.localReady);
        UpdateTexts();
    }
    LOG_INFO("Online menu: X: %s", live ? (s.localReady ? "not ready" : "ready") : "not in a match's room yet");
    HandlerSound(handler, live ? kReadySound : kRefusedSound);
}

// A value row shows its text as the control's On text (the control shows On for the profile's subtitles setting,
// +0x2A, which it is given for the draw).
char __fastcall ValueDraw(uint8_t* handler, void*, uint32_t value)
{
    const int row = RowOf(handler);
    if (row < 0 || kRowDefs[row].button)
        return g_OnOffDraw(handler, nullptr, value);
    if (row == kPubStatus)
        net::LobbyWantList(); // the list kept fresh while Public Rooms is up
    if (row == kStatus || row == kName || row == kMode || row == kPubStatus || row == kRoomName) // once a frame on each screen
        UpdateTexts();
    if (row == kStatus || row == kMode || row == kRoomName)
        KeepOnRightScreen(row);
    if ((row == kMode || row == kRoomName) && net::OnlineTakeStart()) { // both players ready: the host's game starts
        if (net::OnlineStatus().room.mode == 0) {
            LOG_INFO("Online menu: both players ready: Versus");
            GoToVersusSelect();
        } else {
            LOG_INFO("Online menu: both players ready: Cooperative");
            GoToCoopSelect();
        }
    }
    if (row == kPubStatus) {
        ShowRoomNotice(handler);
        PlacePublicRows(handler);
        PublicHeader(handler);
        if (g_RefreshX.Pressed()) {
            net::LobbyRefresh();
            HandlerSound(handler, kReadySound);
        }
        return 1;
    }
    if (row == kMode && LastShellScreen() == MenuKey(kScreenNames[kRoom]))
        CoopAllUnlocked(false); // (back in the room: the game's own lock again; not while it fades to the select)
    if (row == kMode && net::OnlineTakeDrawEnd())
        ShowNotice(handler, T("Three draws: the match is over."));
    if (row == kMode && !g_RoomNotice.empty() && LastShellScreen() == MenuKey(kScreenNames[kRoom])) {
        ShowNotice(handler, g_RoomNotice); // (the host's: its guest went during a match)
        g_RoomNotice.clear();
    }
    if (row == kMode) {
        ShowRoomNotice(handler);
        TitleAsRoomName(handler);
        ReadyLegend(handler);
        RoomLines(handler);
    }
    if (row == kRoomName) {
        LabelAsText(handler, "title", "IDS_PORT_SETTINGS_TITLE");
        PlaceSettingsRows(handler);
    }
    if (!VersusRow(row)) // not in this game mode: nothing of it drawn
        return 1;
    if (row == kStatus && g_LostPopup) {
        g_LostPopup = false;
        ShowPopup(handler, "IDS_PORT_LOST_TITLE", "IDS_PORT_LOST_TEXT");
    }
    LinkRow(handler, row);
    handler[0x23C] = 1;
    if (row == kGap) { // the players' table's header
        float x, y;
        if (ItemPlace(handler, x, y)) {
            MenuTextAt(handler, kLabelColumn, y + kCellDown, T("Players"), kTextBlue, kCellScale);
            MenuTextAt(handler, kValueColumn, y + kCellDown, T("Connection"), kTextBlue, kCellScale);
            MenuTextAt(handler, kReadyColumn, y + kCellDown, T("Status"), kTextBlue, kCellScale);
        }
        return 1;
    }
    MarkFocus(handler, row);
    const bool focused = Focused(handler);
    if (focused && row >= kPub0 && row <= kPubLast) {
        g_PubCursor = row - kPub0;
        g_PubSelected = RoomOfRow(row)->code;
    }
    uint8_t* profile = CurrentProfile();
    const uint8_t saved = profile ? profile[0x2A] : 0;
    if (profile)
        profile[0x2A] = 1;
    const std::string text = ValueId(row);
    SetOnOffTexts(text.c_str(), text.c_str());
    const char result = DrawDimmed(handler, RowDimmed(row), [&] {
        return DrawLabelled(handler, row, [&] { return g_OnOffDraw(handler, nullptr, value); });
    });
    SetOnOffTexts(nullptr, nullptr);
    if (profile)
        profile[0x2A] = saved;
    if (row == kPlayer1 || row == kPlayer2)
        PlayerRowExtras(handler, row);
    if (row == kCode)
        RoomCodeValue(handler);
    if (row >= kPub0 && row <= kPubLast)
        PublicRow(handler, row, focused);
    if (focused && kRowDefs[row].screen == kRoomSettingsScreen) {
        HelpLine(handler, 8, 0, RowHelp(row));
        if (row != kRoomName)
            ValueArrows(handler, row);
    }
    if (focused && row == kName)
        HelpLine(handler, 1, 0, RowHelp(row));
    return result;
}



// B: back as the game's screens go; out of a room, once the player said yes.
char Back(uint8_t* handler, int event, int value)
{
    const int row = RowOf(handler);
    if (row >= 0 && kRowDefs[row].screen == kRoom) {
        const net::OnlineStatusInfo s = net::OnlineStatus();
        if (Idle(s)) {
            GoToShellScreen(kScreenNames[kOnline]);
        } else {
            HandlerSound(handler, kChosenSound);
            if (!AskToLeave(handler, s.host))
                LeaveRoom();
        }
        return 1;
    }
    if (row >= 0 && (kRowDefs[row].screen == kSettingsScreen || kRowDefs[row].screen == kPublicScreen)) {
        GoToShellScreen(kScreenNames[kOnline]);
        return 1;
    }
    if (row >= 0 && kRowDefs[row].screen == kRoomSettingsScreen) {
        g_HostForm = false;
        GoToShellScreen(kScreenNames[Idle(net::OnlineStatus()) ? kOnline : kRoom]);
        return 1;
    }
    return reinterpret_cast<ItemEventFn>(uintptr_t(kItemEvent))(handler, nullptr, event, value);
}

// The cursor past the first or the last room shown: the list moves by one under it (true: taken); past its ends, the
// other end, where the game's own move takes the cursor.
bool ScrollPublic(uint8_t* handler, int step)
{
    const int row = RowOf(handler), last = std::max(0, int(g_PubRooms.size()) - kPubRows);
    if (last == 0 || row != (step < 0 ? kPub0 : kPubLast))
        return false;
    const bool wrap = step < 0 ? g_PubOffset == 0 : g_PubOffset == last;
    g_PubOffset = wrap ? (step < 0 ? last : 0) : g_PubOffset + step;
    g_PubSelected.clear();
    if (!wrap) {
        if (const net::PublicRoom* r = RoomOfRow(row))
            g_PubSelected = r->code;
        HandlerSound(handler, kReadySound);
    }
    return !wrap;
}

char __fastcall ValueEvent(uint8_t* handler, void*, int event, int value)
{
    if (NoticeTakes(event, value))
        return 1;
    if (event == kB)
        return Back(handler, event, value);
    if ((event == kUp || event == kDown) && ScrollPublic(handler, event == kUp ? -1 : 1))
        return 1;
    if (event != kLeft && event != kRight && event != kChosen)
        return g_OnOffEvent(handler, nullptr, event, value);
    const int row = RowOf(handler);
    if (row < 0 || RowDisabled(row)) {
        static int refused = 0;
        if (row >= 0 && refused < 20 && kRowDefs[row].screen == kRoomSettingsScreen) {
            ++refused;
            LOG_INFO("Online menu: %s refused (%s)", kRowDefs[row].name,
                net::OnlineStatus().host ? "not now" : "the host's setting");
        }
        return 1;
    }
    const net::OnlineStatusInfo s = net::OnlineStatus();
    if (row == kCode) { // Copy Code (the row says so for 2 s)
        if (event != kChosen)
            return 1;
        if (CopyToClipboard(s.roomCode)) {
            g_Copied = s.roomCode;
            g_CopiedAt = GetTickCount64();
            g_OnOffEvent(handler, nullptr, event, value); // its sound
        }
        return 1;
    }
    if (row == kName && event == kChosen) {
        OpenKeyboard(KeyboardFor::Name);
        return 1;
    }
    if (row == kRoomName && event == kChosen) {
        OpenKeyboard(KeyboardFor::RoomName);
        return 1;
    }
    if (row >= kPub0 && row <= kPubLast) { // a public room: join it (the game's Yes/No first)
        const net::PublicRoom* shown = RoomOfRow(row);
        if (event != kChosen || !shown)
            return 1;
        const net::PublicRoom r = *shown;
        if (r.players >= r.slots) {
            ShowNotice(handler, T("This room is full."));
            return 1;
        }
        g_PendingJoin = r.code;
        g_PendingJoinName = r.name;
        SetMenuText("IDS_PORT_JOIN_TEXT", Wide(Tf("Join {0}?", { Shorten(r.name, 24) })));
        if (!ShowYesNo(handler, "IDS_PORT_JOIN_TITLE", "IDS_PORT_JOIN_TEXT"))
            g_PendingJoin.clear();
        return 1;
    }
    net::OnlineRoomSettings room = s.room;
    const int step = event == kLeft ? -1 : 1;
    if (row == kGameMode) {
        room.mode = room.mode ? 0 : 1; // Versus, Cooperative
    } else if (row == kRounds) {
        int at = 0;
        for (int i = 0; i < int(std::size(kRoundChoices)); ++i)
            if (kRoundChoices[i] == room.rounds)
                at = i;
        at = (at + step + int(std::size(kRoundChoices))) % int(std::size(kRoundChoices));
        room.rounds = kRoundChoices[at];
    } else if (row == kTime) {
        int at = 0;
        for (int i = 0; i < int(std::size(kTimeChoices)); ++i)
            if (kTimeChoices[i] == room.time)
                at = i;
        at = (at + step + int(std::size(kTimeChoices))) % int(std::size(kTimeChoices));
        room.time = kTimeChoices[at];
    } else if (row == kArena) {
        room.arena = uint8_t((room.arena + step + 4) % 4); // the host, random, the loser, the winner
    } else if (row == kRematch) {
        room.rematch = room.rematch ? 0 : 1;
    } else if (row == kPublic) {
        room.open = room.open ? 0 : 1; // listed in Public Rooms
    } else {
        return 1;
    }
    net::SetOnlineRoom(room);
    KeepRoomSettings(room);
    UpdateTexts();
    g_OnOffEvent(handler, nullptr, event, value); // its sound
    return 1;
}

// Start: both games to the Versus fighters' select (the Versus row's own way: the profile's mode bytes +0x32 and +0x33
// cleared, 0x2CBEC0); the guest's follows the host's screen.
bool GoToVersusSelect()
{
    __try {
        if (uint8_t* profile = CurrentProfile()) {
            profile[0x32] = 0;
            profile[0x33] = 0;
        }
        // the shell gives its screens the events of two pads only, player 1's ([[0x7F33F0]+0x414]) and player 2's
        // (+0x418; 0x2A82D0): the host's pad and the guest's, on both games (the select screen then gives player 1's
        // to player 1, the other's to player 2: 0x2D54A0)
        if (uint8_t* shellState = *reinterpret_cast<uint8_t**>(uintptr_t(Va(0x007F33F0)))) {
            *reinterpret_cast<int*>(shellState + 0x414) = 0;
            *reinterpret_cast<int*>(shellState + 0x418) = 1;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return GoToShellScreen("select_jedi");
}

// Online, every Cooperative mission can be played (whatever the host's profile has unlocked; nothing saved): the
// select's list takes each mission's lock from the profile as it is built (ChallengeList's slot 5, 0x2D40D0: at
// 0x2D41E3 `mov dl, [profile + mission + 0x2B6]; test dl, dl; setne dl`, its Unlocked), which the port makes
// `mov dl, 1` for the online select, and gives back as the room or the main menu is up again.
static GAME_VA(kCoopUnlockedAt, 0x002D41E3);
constexpr uint8_t kCoopUnlockedGame[12] = { 0x8A, 0x94, 0x01, 0xB6, 0x02, 0x00, 0x00, 0x84, 0xD2, 0x0F, 0x95, 0xC2 };
constexpr uint8_t kCoopUnlockedAll[12] = { 0xB2, 0x01, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };
bool g_CoopAllUnlocked = false;

void CoopAllUnlocked(bool all)
{
    if (all == g_CoopAllUnlocked)
        return;
    if (std::memcmp(reinterpret_cast<const void*>(uintptr_t(kCoopUnlockedAt)), all ? kCoopUnlockedGame : kCoopUnlockedAll,
            sizeof kCoopUnlockedGame) != 0) {
        LOG_WARN("Online menu: the Cooperative select's lock is not as expected; left as it is");
        return;
    }
    PatchBytes(kCoopUnlockedAt, all ? kCoopUnlockedAll : kCoopUnlockedGame, sizeof kCoopUnlockedGame);
    g_CoopAllUnlocked = all;
    LOG_INFO("Online menu: Cooperative missions %s", all ? "all unlocked for the online select" : "locked as the profile has them");
}

// Cooperative: both games to its missions' select (the Multi Player > Cooperative row's own way, 0x2CBEC0's case 3:
// the profile's +0x31 cleared; the row asks for the mode unlocked, +0x2B6, which an online room does not), the shell
// given both pads as for Versus.
bool GoToCoopSelect()
{
    __try {
        if (uint8_t* profile = CurrentProfile()) {
            LOG_INFO("Online menu: Cooperative %s in the host's profile", profile[0x2B6] ? "unlocked" : "not unlocked");
            profile[0x31] = 0;
        }
        CoopAllUnlocked(true);
        if (uint8_t* shellState = *reinterpret_cast<uint8_t**>(uintptr_t(Va(0x007F33F0)))) {
            *reinterpret_cast<int*>(shellState + 0x414) = 0;
            *reinterpret_cast<int*>(shellState + 0x418) = 1;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return GoToShellScreen("select_challenge");
}

// Create Room: the room made with Host Game's settings, and its screen; else the game's popup says why.
bool HostGame(uint8_t* owner)
{
    g_Note.clear();
    g_Copied.clear();
    g_Typed.clear();
    LOG_INFO("Online menu: Host Game");
    const net::OnlineRoomSettings room = net::OnlineStatus().room;
    const bool hosting = net::OnlineHost();
    if (hosting) {
        g_HostForm = false;
        net::SetOnlineRoom(room);
        GoToShellScreen(kScreenNames[kRoom]);
    } else {
        ShowNotice(owner, PlayerReason(net::OnlineStatus().message, N_("The room could not be opened.")));
    }
    UpdateTexts();
    return hosting;
}

char __fastcall ButtonEvent(uint8_t* handler, void*, int event, int value)
{
    if (NoticeTakes(event, value))
        return 1;
    const int row = RowOf(handler);
    if (event == kB)
        return Back(handler, event, value);
    if (row < 0 || event != kChosen)
        return g_ButtonEvent(handler, nullptr, event, value);
    if (RowDisabled(row))
        return 1;
    switch (row) {
    case kHost:
        g_Note.clear();
        g_Copied.clear();
        g_Typed.clear();
        LOG_INFO("Online menu: Host Game");
        if (!net::OnlineHost())
            g_Note = Shorten(net::OnlineStatus().message, 40);
        else
            GoToShellScreen(kScreenNames[kRoom]);
        UpdateTexts();
        return 1;
    case kJoin:
        LOG_INFO("Online menu: Join Game");
        OpenKeyboard(KeyboardFor::Code);
        return 1;
    case kSettings:
        GoToShellScreen(kScreenNames[kSettingsScreen]);
        return 1;
    case kRoomSettings:
        GoToShellScreen(kScreenNames[kRoomSettingsScreen]);
        return 1;
    case kCreate:
        HostGame(handler);
        return 1;
    default:
        return 1;
    }
}

DrawFn g_ButtonDraw = nullptr;

char __fastcall ButtonDraw(uint8_t* handler, void*, uint32_t value)
{
    const int row = RowOf(handler);
    if (row < 0)
        return g_ButtonDraw(handler, nullptr, value);
    if (row == kHost)
        UpdateTexts();
    LinkRow(handler, row);
    MarkFocus(handler, row);
    if (row == kCreate && !g_HostForm) // (Host Game's alone)
        return 1;
    if (row == kCreate && Focused(handler))
        HelpLine(handler, 8, 0, RowHelp(row));
    return DrawDimmed(handler, RowDimmed(row), [&] { return g_ButtonDraw(handler, nullptr, value); });
}

uint8_t* MakeValue()
{
    uint8_t* handler = reinterpret_cast<uint8_t*(__cdecl*)()>(uintptr_t(kMakeOnOff))();
    if (handler)
        *reinterpret_cast<uint32_t**>(handler) = g_ValueVtable;
    if (handler == g_FocusHidden) // (a new row where an old one was)
        g_FocusHidden = nullptr;
    return handler;
}
uint8_t* __fastcall MakeValueSlot(uint8_t*, void*) { return MakeValue(); }
uint8_t* MakeButton()
{
    uint8_t* handler = reinterpret_cast<uint8_t*(__cdecl*)()>(uintptr_t(kMakeButton))();
    if (handler)
        *reinterpret_cast<uint32_t**>(handler) = g_ButtonVtable;
    if (handler == g_FocusHidden) // (a new row where an old one was)
        g_FocusHidden = nullptr;
    return handler;
}
uint8_t* __fastcall MakeButtonSlot(uint8_t*, void*) { return MakeButton(); }
void __fastcall Nothing(uint8_t*, void*) {}

// --- The code keyboard -----------------------------------------------------------------------------------------------
static GAME_VA(kMakeCodesKeyboard, 0x002D1740);
static GAME_VA(kCodesKeyboardVtable, 0x005D61E0);
static GAME_VA(kCodesKeyboardInit, 0x002D0420);
static GAME_VA(kKeyboardDraw, 0x002D0820);
static GAME_VA(kCodesKeyboardDone, 0x002D0930);
static GAME_VA(kKeyboardClear, 0x002D0460);
constexpr int kInitSlot = 0, kDrawSlot = 3, kMakeSlot = 10, kSoundSlot = 11, kDoneSlot = 29, kClearSlot = 30;
constexpr int kErrorSound = 0x10;
constexpr int kTextAt = 0x28, kTextEnd = 0x48, kMaxLength = 0x24, kBackKey = 0x50, kSpaceKey = 0x54, kDoneKey = 0x58;
constexpr int kCodeLength = 15; // the text holds 16 characters, its end mark one
bool g_PasteDown = false;
KeyboardFor g_KeyboardFor = KeyboardFor::Code; // what the keyboard types: a room code, the player's name, the room's
bool g_KeyboardForName = false;                 // a name (the player's or the room's), not a room code

void Sound(uint8_t* keyboard, int id)
{
    reinterpret_cast<void(__fastcall*)(uint8_t*, void*, int)>(
        (*reinterpret_cast<void* const* const*>(keyboard))[kSoundSlot])(keyboard, nullptr, id);
}

std::string KeyboardText(uint8_t* keyboard)
{
    const wchar_t* text = reinterpret_cast<const wchar_t*>(keyboard + kTextAt);
    const wchar_t* end = *reinterpret_cast<wchar_t* const*>(keyboard + kTextEnd);
    std::string out;
    for (const wchar_t* c = text; c < end && c < text + kCodeLength + 1 && *c; ++c)
        out += char(*c);
    return out;
}

void SetKeyboardText(uint8_t* keyboard, const std::string& text)
{
    wchar_t* buffer = reinterpret_cast<wchar_t*>(keyboard + kTextAt);
    const int most = std::min(*reinterpret_cast<int*>(keyboard + kMaxLength), kCodeLength);
    int n = 0;
    for (char c : text) {
        if (n >= most)
            break;
        if (c >= 'a' && c <= 'z')
            c = char(c - 'a' + 'A');
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c == ' ' && g_KeyboardForName) ||
            (c == '\'' && g_KeyboardFor == KeyboardFor::RoomName))
            buffer[n++] = wchar_t(c);
    }
    buffer[n] = 0;
    *reinterpret_cast<wchar_t**>(keyboard + kTextEnd) = buffer + n;
    for (int key : { kBackKey, kSpaceKey, kDoneKey })
        if (uint8_t* handler = *reinterpret_cast<uint8_t**>(keyboard + key))
            handler[0x20] = n == 0 ? 1 : 0;
}

bool Paste(uint8_t* keyboard);

bool g_KeyboardTitleNew = false; // (its title just set: a name's letters to count again)
bool g_KeyboardFill = false; // the keyboard just opened: its text to set (its screen is made once, its init run then)

void FillKeyboard(uint8_t* keyboard)
{
    *reinterpret_cast<int*>(keyboard + kMaxLength) = g_KeyboardFor == KeyboardFor::Name ? net::kPlayerNameMax : kCodeLength;
    std::string text;
    if (g_KeyboardFor == KeyboardFor::Name) {
        text = net::OnlinePlayerName();
        if (text == "NONAME")
            text.clear();
    } else if (g_KeyboardFor == KeyboardFor::RoomName) {
        const net::OnlineStatusInfo s = net::OnlineStatus();
        text = s.room.name[0] ? std::string(s.room.name) : DefaultRoomName();
        if (text.size() > size_t(kCodeLength) && text == DefaultRoomName())
            text = net::OnlinePlayerName(); // (the default name cut would lose the player's end)
    }
    SetKeyboardText(keyboard, text);
}

void __fastcall KeyboardInit(uint8_t* keyboard, void*)
{
    reinterpret_cast<void(__fastcall*)(uint8_t*, void*)>(uintptr_t(kCodesKeyboardInit))(keyboard, nullptr);
    g_PasteDown = true; // a Ctrl+V held from before the screen does not count
    FillKeyboard(keyboard);
}

// The keys of a room code's letters read as digits are disabled, as the game disables Back, Space and Done on an
// empty text (their handler's +0x20): each key is an item of the keyboard's screen named by its letter, found as the
// keyboard finds those three (kFindItem: the screen's items [item+0x24], name), its handler at +0x80. A letter key's
// draw (0x2D0F90) has no disabled look of its own (the wide buttons' 0x2D1280 has): its text, drawn in its item's
// colour (+0x94, RGBA), is dimmed as theirs is, and its own colour given back for a name.
std::vector<std::pair<uint8_t*, uint32_t>> g_KeyColours; // the dimmed keys' items and their own colours
ULONGLONG g_CodeKeyboardAt = 0;                          // the code keyboard last drawn (the paste legend: the HUD)
bool g_PastePrompt = false; // the code screen has the game's own Paste prompt (else the HUD draws one)

bool KeyColourRaw(uint8_t* key, uint32_t& colour, bool write)
{
    __try {
        uint32_t& field = *reinterpret_cast<uint32_t*>(key + 0x94);
        if (write)
            field = colour;
        else
            colour = field;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void DimKey(uint8_t* key, bool dim)
{
    auto it = std::find_if(g_KeyColours.begin(), g_KeyColours.end(), [&](const auto& e) { return e.first == key; });
    if (!dim) {
        if (it != g_KeyColours.end())
            KeyColourRaw(key, it->second, true);
        return;
    }
    if (it == g_KeyColours.end()) {
        uint32_t own = 0;
        if (!KeyColourRaw(key, own, false))
            return;
        g_KeyColours.push_back({ key, own });
        it = g_KeyColours.end() - 1;
    }
    const uint32_t own = it->second;
    auto part = [&](int shift, float k) { return uint32_t(float((own >> shift) & 0xFF) * k) << shift; };
    uint32_t dimmed = part(0, 0.45f) | part(8, 0.45f) | part(16, 0.45f) | part(24, 0.55f);
    KeyColourRaw(key, dimmed, true);
}

int FindRefusedKeysRaw(uint8_t* keyboard, uint8_t* (&found)[4])
{
    int count = 0;
    __try {
        const uint8_t* item = *reinterpret_cast<uint8_t* const*>(keyboard + 8);
        uint8_t* items = item ? *reinterpret_cast<uint8_t* const*>(item + 0x24) : nullptr;
        if (!items)
            return 0;
        for (const char letter : { 'S', 'D', 'O', 'B' }) {
            const char name[2] = { letter, 0 };
            uint8_t* key = reinterpret_cast<uint8_t*(__fastcall*)(uint8_t*, void*, const char*)>(uintptr_t(kFindItem))(
                items, nullptr, name);
            uint8_t* handler = key ? *reinterpret_cast<uint8_t**>(key + 0x80) : nullptr;
            if (handler)
                handler[0x20] = g_KeyboardForName ? 0 : 1;
            if (key)
                found[count++] = key;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return count;
}

// The keyboard's title (its screen's "title" item) pointed at the port's text each frame: the screen is made once and
// its title kept its first text (Enter the Room Code for a name too).
void KeyboardTitle(uint8_t* keyboard)
{
    __try {
        const uint8_t* item = *reinterpret_cast<uint8_t* const*>(keyboard + 8);
        uint8_t* items = item ? *reinterpret_cast<uint8_t* const*>(item + 0x24) : nullptr;
        uint8_t* title = items ? reinterpret_cast<uint8_t*(__fastcall*)(uint8_t*, void*, const char*)>(
            uintptr_t(kFindItem))(items, nullptr, "title") : nullptr;
        const wchar_t* text = MenuTextBuffer("IDS_PORT_ONLINE_ENTER_CODE");
        if (title && text)
            *reinterpret_cast<const void**>(title + 0x44) = text;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// A key of the keyboard's screen by its name (null when none).
uint8_t* KeyboardKeyRaw(uint8_t* keyboard, const char* name)
{
    __try {
        const uint8_t* item = *reinterpret_cast<uint8_t* const*>(keyboard + 8);
        uint8_t* items = item ? *reinterpret_cast<uint8_t* const*>(item + 0x24) : nullptr;
        return items ? reinterpret_cast<uint8_t*(__fastcall*)(uint8_t*, void*, const char*)>(uintptr_t(kFindItem))(
            items, nullptr, name) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void DisableRefusedKeys(uint8_t* keyboard)
{
    uint8_t* keys[4] = {};
    const int n = FindRefusedKeysRaw(keyboard, keys);
    if (!g_KeyboardForName) {
        for (int i = 0; i < n; ++i)
            DimKey(keys[i], true);
        return;
    }
    // A name takes every key: each in an open key's colour (A's), whatever was kept of them (a code's keyboard drawn
    // earlier on another screen of the same keys, or none).
    uint32_t open = 0;
    uint8_t* a = KeyboardKeyRaw(keyboard, "A");
    if (!a || !KeyColourRaw(a, open, false))
        return;
    for (int i = 0; i < n; ++i) {
        KeyColourRaw(keys[i], open, true);
        g_KeyColours.erase(std::remove_if(g_KeyColours.begin(), g_KeyColours.end(),
                               [&](const auto& e) { return e.first == keys[i]; }),
            g_KeyColours.end());
    }
}

// A name's keyboard: Paste's place in the footer is Done's other key's (DoneByStartOrEnter): its icon the port's
// (a controller's Start, or the PC's Enter key, as the keyboard's prompts draw keys: the player's last input), drawn
// where Paste's was (a wider one growing from its right side, as the footers' caps do), its text Done; a room code's:
// Paste again.
void PasteOrDone(uint8_t* keyboard)
{
    uint8_t* text = KeyboardKeyRaw(keyboard, "pastetext");
    uint8_t* icon = KeyboardKeyRaw(keyboard, "pastebutton");
    if (!text || !icon)
        return;
    const wchar_t* words = MenuTextBuffer(g_KeyboardForName ? "IDS_PORT_KEYBOARD_DONE" : "IDS_PORT_ONLINE_PASTE");
    float iconX = 0, iconY = 0, alpha = 1.0f;
    __try {
        if (words)
            *reinterpret_cast<const void**>(text + 0x44) = words;
        iconX = float(*reinterpret_cast<const int16_t*>(icon + 0xE4)) / 32.0f;
        alpha = float(text[0x97]) / 255.0f; // (the footer's fade)
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return;
    }
    const HiddenItem& h = g_HiddenItems[14]; // (Paste's icon, out of sight: its own place kept)
    if (!g_KeyboardForName || h.item != icon || !h.hidden)
        return;
    iconY = float(h.y) / 32.0f;
    const bool keyboardKeys = input::KeyboardPrompts();
    void* picture = nullptr;
    int width = 32, left = 0, right = 32;
    if (!ButtonPicture(keyboardKeys, keyboardKeys ? "ENTER" : "START", picture, width, left, right))
        return;
    const float x0 = iconX + 32.0f - float(right); // its drawn part's right side where the icon's is
    DrawHandle(picture, x0, iconY, x0 + float(width), iconY + 32.0f, 1.0f, alpha);
}

// Ctrl+V: the clipboard's code (its letters and digits) as the text.
void __fastcall KeyboardDraw(uint8_t* keyboard, void*, uint32_t value)
{
    if (g_KeyboardFill) {
        g_KeyboardFill = false;
        FillKeyboard(keyboard);
    }
    const bool down = !g_KeyboardForName && GameWindowActive() && (GetAsyncKeyState(VK_CONTROL) & 0x8000) &&
        (GetAsyncKeyState('V') & 0x8000);
    if (down && !g_PasteDown)
        Paste(keyboard);
    g_PasteDown = down;
    if (!g_KeyboardForName) {
        g_CodeKeyboardAt = GetTickCount64();
        ShowRoomNotice(keyboard, "popup"); // a join asked here: its popup (the code screen's own)
    }
    DisableRefusedKeys(keyboard);
    static size_t shown = ~size_t(0); // a name's title counts its letters (the keyboard takes no more at the last)
    if (g_KeyboardFor != KeyboardFor::Name) {
        shown = ~size_t(0);
    } else if (const size_t count = KeyboardText(keyboard).size(); count != shown || g_KeyboardTitleNew) {
        shown = count;
        SetMenuText("IDS_PORT_ONLINE_ENTER_CODE", Tw("Enter your Name") + L" (" + std::to_wstring(count) + L" / " +
            std::to_wstring(net::kPlayerNameMax) + L")");
    }
    g_KeyboardTitleNew = false;
    KeyboardTitle(keyboard);
    ShowItem(keyboard, 14, "pastebutton", !g_KeyboardForName); // Paste is a room code's alone (Y does nothing for a name)
    PasteOrDone(keyboard);
    reinterpret_cast<void(__fastcall*)(uint8_t*, void*, uint32_t)>(uintptr_t(kKeyboardDraw))(keyboard, nullptr, value);
}

// Y on any key (the keys' events, vtables 0x5D5FA0 Key, 0x5D60F0 Space, 0x5D6010 Back, 0x5D6080 Done: their
// keyboard is the parent item's handler, item +0x28, its +0x80) pastes too, for a controller.
constexpr int kY = 0x2C;
uint32_t kKeyVtables[] = { 0x005D5FA0, 0x005D60F0, 0x005D6010, 0x005D6080 };
GAME_VAS(kKeyVtables);
uint32_t kKeyEvents[] = { 0x002D05D0, 0x002D0680, 0x002D0700, 0x002D0760 };
GAME_VAS(kKeyEvents);
constexpr int kEventSlot = 4;

bool Paste(uint8_t* keyboard)
{
    if (g_KeyboardForName || !Idle(net::OnlineStatus()))
        return false;
    const std::string text = ClipboardText();
    net::Endpoint a, b;
    if (!net::ReadRoomCode(text, 0, a, b)) {
        Sound(keyboard, kErrorSound);
        return false;
    }
    SetKeyboardText(keyboard, text);
    LOG_INFO("Online menu: room code pasted");
    return true;
}

// A room code's letters read as digits (S, D, O, B: 5, 0, 0, 8), which it has none of.
bool IsCodeLetterRefused(wchar_t c)
{
    return c == L'S' || c == L'D' || c == L'O' || c == L'B';
}

void __fastcall KeyboardDone(uint8_t* keyboard, void*);

// Start (a controller's) or Enter (the PC's keyboard, otherwise A on the key under the cursor) on any key: Done, as
// its key does (nothing on an empty text, as the game's Done is disabled then).
bool DoneByStartOrEnter(uint8_t* key, int event)
{
    const bool enter = event == kChosen && GameWindowActive() && (GetAsyncKeyState(VK_RETURN) & 0x8000);
    const bool start = event == 0x25 && !(GameWindowActive() && (GetAsyncKeyState(VK_ESCAPE) & 0x8000));
    if (!enter && !start)
        return false;
    const uint8_t* item = *reinterpret_cast<uint8_t**>(key + 8);
    const uint8_t* parent = item ? *reinterpret_cast<uint8_t* const*>(item + 0x28) : nullptr;
    uint8_t* keyboard = parent ? *reinterpret_cast<uint8_t* const*>(parent + 0x80) : nullptr;
    if (!keyboard || *reinterpret_cast<uint32_t**>(keyboard) != g_KeyboardVtable)
        return false;
    if (KeyboardText(keyboard).empty()) {
        Sound(keyboard, kErrorSound);
        return true;
    }
    KeyboardDone(keyboard, nullptr);
    return true;
}

template <int I>
char __fastcall KeyEvent(uint8_t* key, void*, int event, int value)
{
    if (DoneByStartOrEnter(key, event))
        return 1;
    if (event == kB) { // back: to the main menu (a code) or Online Settings (a name), not to the Codes screen's own
        const uint8_t* item = *reinterpret_cast<uint8_t**>(key + 8);
        const uint8_t* parent = item ? *reinterpret_cast<uint8_t* const*>(item + 0x28) : nullptr;
        uint8_t* keyboard = parent ? *reinterpret_cast<uint8_t* const*>(parent + 0x80) : nullptr;
        if (keyboard && *reinterpret_cast<uint32_t**>(keyboard) == g_KeyboardVtable) {
            GoToShellScreen(kScreenNames[g_KeyboardFor == KeyboardFor::Name ? kSettingsScreen :
                g_KeyboardFor == KeyboardFor::RoomName ? kRoomSettingsScreen : kOnline]);
            return 1;
        }
    }
    if (event == kY) {
        const uint8_t* item = *reinterpret_cast<uint8_t**>(key + 8);
        const uint8_t* parent = item ? *reinterpret_cast<uint8_t* const*>(item + 0x28) : nullptr;
        uint8_t* keyboard = parent ? *reinterpret_cast<uint8_t* const*>(parent + 0x80) : nullptr;
        if (keyboard && *reinterpret_cast<uint32_t**>(keyboard) == g_KeyboardVtable) {
            Paste(keyboard);
            return 1;
        }
    }
    const char result = reinterpret_cast<ItemEventFn>(uintptr_t(kKeyEvents[I]))(key, nullptr, event, value);
    if (I == 0 && !g_KeyboardForName) { // a room code has no S, D, O or B (read as 5, 0, 8): those keys type nothing
        const uint8_t* item = *reinterpret_cast<uint8_t**>(key + 8);
        const uint8_t* parent = item ? *reinterpret_cast<uint8_t* const*>(item + 0x28) : nullptr;
        uint8_t* keyboard = parent ? *reinterpret_cast<uint8_t* const*>(parent + 0x80) : nullptr;
        if (keyboard && *reinterpret_cast<uint32_t**>(keyboard) == g_KeyboardVtable) {
            const std::string text = KeyboardText(keyboard);
            std::string kept;
            for (char c : text)
                if (!IsCodeLetterRefused(wchar_t(c)))
                    kept += c;
            if (kept != text) {
                SetKeyboardText(keyboard, kept);
                Sound(keyboard, kErrorSound);
            }
        }
    }
    return result;
}
constexpr ItemEventFn kKeyHooks[] = { &KeyEvent<0>, &KeyEvent<1>, &KeyEvent<2>, &KeyEvent<3> };


// Done: joins with the code typed (back to the online screen), or refuses it.
void __fastcall KeyboardDone(uint8_t* keyboard, void*)
{
    if (g_KeyboardFor == KeyboardFor::Name) { // Online Settings: the name
        net::SetOnlinePlayerName(KeyboardText(keyboard));
        reinterpret_cast<void(__fastcall*)(uint8_t*, void*)>(uintptr_t(kKeyboardClear))(keyboard, nullptr);
        UpdateTexts();
        GoToShellScreen(kScreenNames[kSettingsScreen]);
        return;
    }
    if (g_KeyboardFor == KeyboardFor::RoomName) { // Room Settings: the room's name (never empty)
        SetRoomName(KeyboardText(keyboard));
        reinterpret_cast<void(__fastcall*)(uint8_t*, void*)>(uintptr_t(kKeyboardClear))(keyboard, nullptr);
        UpdateTexts();
        GoToShellScreen(kScreenNames[kRoomSettingsScreen]);
        return;
    }
    if (!Idle(net::OnlineStatus()))
        return;
    const std::string code = KeyboardText(keyboard);
    net::Endpoint a, b;
    if (!net::ReadRoomCode(code, 0, a, b)) {
        Sound(keyboard, kErrorSound);
        LOG_INFO("Online menu: room code \"%s\" refused", code.c_str());
        ShowNotice(keyboard, code.size() < size_t(kCodeLength) ? T("A room code has 15 characters.") :
            T("This room code is not right."), "popup");
        return;
    }
    g_Typed = code.substr(0, 5) + "-" + code.substr(5, 5) + "-" + code.substr(10);
    g_Note.clear();
    LOG_INFO("Online menu: joining with %s", g_Typed.c_str());
    if (!net::OnlineJoin(code))
        g_Note = PlayerReason(net::OnlineStatus().message, N_("The room could not be joined."));
    reinterpret_cast<void(__fastcall*)(uint8_t*, void*)>(uintptr_t(kKeyboardClear))(keyboard, nullptr);
    UpdateTexts();
    if (g_Note.empty()) { // the game's popup here while joining (both games then restart, to the room)
        g_PendingJoinName.clear();
        g_JoinNotice = g_JoinWatch = true;
    } else {
        ShowNotice(keyboard, g_Note, "popup"); // the code screen's own popup (its item "popup")
    }
}

// The keyboard set for a room code, the player's name or the room's (its screen opened by the caller).
void PrepareKeyboard(KeyboardFor what)
{
    g_KeyboardFor = what;
    g_KeyboardForName = what != KeyboardFor::Code;
    g_KeyboardFill = g_KeyboardTitleNew = true;
    SetMenuText("IDS_PORT_ONLINE_ENTER_CODE", what == KeyboardFor::Name ? Tw("Enter your Name") :
        what == KeyboardFor::RoomName ? Tw("Enter the Room Name") : Tw("Enter the Room Code"));
}

void OpenKeyboard(KeyboardFor what)
{
    PrepareKeyboard(what);
    GoToShellScreen(kCodeScreen);
}

uint8_t* MakeKeyboard()
{
    uint8_t* keyboard = reinterpret_cast<uint8_t*(__cdecl*)()>(uintptr_t(kMakeCodesKeyboard))();
    if (keyboard)
        *reinterpret_cast<uint32_t**>(keyboard) = g_KeyboardVtable;
    return keyboard;
}
uint8_t* __fastcall MakeKeyboardSlot(uint8_t*, void*) { return MakeKeyboard(); }

// --- The screens -----------------------------------------------------------------------------------------------------
// A top-level item without children: where it starts and where the next item starts.
bool LeafItem(const std::vector<uint8_t>& data, const std::string& name, size_t& begin, size_t& end)
{
    const std::vector<uint8_t> item = MenuString("screenItem");
    std::vector<uint8_t> what = item;
    const std::vector<uint8_t> n = MenuString(name);
    what.insert(what.end(), n.begin(), n.end());
    begin = MenuFind(data, what, 0, data.size());
    if (begin == std::string::npos)
        return false;
    end = MenuFind(data, item, begin + 1, data.size());
    return end != std::string::npos;
}

// An item's x (after "screenItem", its name and a u32).
void SetItemX(std::vector<uint8_t>& data, size_t item, float x)
{
    std::memcpy(data.data() + ItemY(data, item) - 4, &x, 4);
}

// The code screen: the game's Codes screen (its keyboard the port's), and in its footer a fourth prompt, Y Paste: a
// copy of the Back prompt (its ButtonIcon's icon, 82 bytes after its name, item +0x84: 0 A, 1 Y, 2 B, 3 X; the
// texture interfc\front_end\s_buttons_xbox_<letter>, 0x2C4C90) and of its text. The
// prompts are spread again: Scroll, Select, Paste, Back.
// A screen's top-level item count raised by `added`: the word just before its first item ("screenItem", its tag).
bool AddScreenItems(std::vector<uint8_t>& data, uint32_t added)
{
    const size_t first = MenuFind(data, MenuString("screenItem"), 0, data.size());
    if (first == std::string::npos || first < 4)
        return false;
    uint32_t items;
    std::memcpy(&items, data.data() + first - 4, 4);
    LOG_INFO("Online menu: the screen's items: %u at %zu, now %u", items, first - 4, items + added);
    items += added;
    std::memcpy(data.data() + first - 4, &items, 4);
    return true;
}

bool BuildCodeScreen(std::vector<uint8_t>& data)
{
    if (!ReadDiscResource(kCodesFile, data))
        return false;
    size_t end = 64;
    bool ok = MenuReplaceString(data, 0, end, "codes", kCodeScreen);
    end = data.size();
    ok = ok && MenuReplaceString(data, 0, end, "IDS_SHELL_ENTER_CODE", "IDS_PORT_ONLINE_ENTER_CODE");
    end = data.size();
    ok = ok && MenuReplaceString(data, 0, end, "CodesKeyboard", "OnlineKeyboard");
    if (!ok) {
        LOG_WARN("Online menu: the Codes screen is not as expected; no code screen");
        return false;
    }
    size_t iconBegin, iconEnd, textBegin, textEnd;
    // the footer's prompts spread for a fourth (Scroll, Select, Paste, Back): Paste the game's own (below) or, without
    // it, the HUD's in its place (OnlinePasteSlot)
    const struct { const char* name; float x; } spread[] = { { "selectbutton", 228 }, { "select", 261 },
        { "backbutton", 494 }, { "cancel", 527 } };
    for (const auto& p : spread) {
        size_t b, en;
        if (LeafItem(data, p.name, b, en))
            SetItemX(data, b, p.x);
    }
    // The game's own Paste prompt (Y; the key bound to Y's cap with the keyboard's prompts: prompts.cpp), Back's icon
    // and text copied (the screen's item count: the word before its first item). SWROTS_TEST_PASTEMODE: test modes
    // (text, icon..., -end, dup...; none: no prompt, the HUD's).
    char mode[16] = "y";
    if (GetEnvironmentVariableA("SWROTS_TEST_PASTEMODE", mode, sizeof(mode)) && std::strcmp(mode, "none") == 0)
        return true;
    if (std::strncmp(mode, "dup", 3) == 0) { // tests: an exact copy of an item (dup: Back's prompt after it; dup-veil:
                                             // the screen's first item after it), the count one more
        size_t b, en;
        if (!LeafItem(data, std::strcmp(mode, "dup-veil") == 0 ? "screenveil" : "backbutton", b, en))
            return true;
        const std::vector<uint8_t> copy(data.begin() + b, data.begin() + en);
        data.insert(data.begin() + en, copy.begin(), copy.end());
        if (!AddScreenItems(data, 1))
            return true;
        uint32_t items = 0;
        LOG_INFO("Online menu: test: %s (%zu bytes copied, %u items)", mode, copy.size(), items);
        return true;
    }
    if (!LeafItem(data, "backbutton", iconBegin, iconEnd) || !LeafItem(data, "cancel", textBegin, textEnd) ||
        iconBegin + 18 + 10 + 82 >= iconEnd) {
        LOG_WARN("Online menu: the Codes screen's prompts are not as expected; no Paste prompt");
        return true;
    }
    std::vector<uint8_t> icon(data.begin() + iconBegin, data.begin() + iconEnd);
    std::vector<uint8_t> text(data.begin() + textBegin, data.begin() + textEnd);
    size_t e = icon.size();
    MenuReplaceString(icon, 0, e, "backbutton", "pastebutton");
    icon[18 + 11 + 82] = std::strcmp(mode, "icon0") == 0 ? 0 : std::strcmp(mode, "icon3") == 0 ? 3 :
        std::strcmp(mode, "icon2") == 0 ? 2 : 1; // Y
    e = text.size();
    MenuReplaceString(text, 0, e, "cancel", "pastetext");
    e = text.size();
    if (!MenuReplaceString(text, 0, e, "IDS_BACK", "IDS_PORT_ONLINE_PASTE"))
        return true;
    // the new prompt after the Back text; then the places, from the right: Back 485/518, Paste 375/408, Select 265/298
    // test modes: y (the icon and the text), text (the text alone), icon / icon0 / icon2 / icon3 (the icon alone)
    const bool iconOnly = std::strncmp(mode, "icon", 4) == 0, textOnly = std::strncmp(mode, "text", 4) == 0;
    std::vector<uint8_t> both;
    if (!textOnly)
        both = icon;
    if (!iconOnly)
        both.insert(both.end(), text.begin(), text.end());
    // "-end" modes: after the screen's last item (before the transition controllers' count) instead of after Back's
    size_t at = textEnd;
    if (std::strstr(mode, "-end")) {
        const size_t sets = MenuFind(data, MenuString("textureSet"), 0, data.size());
        uint32_t transitions = 1;
        if (sets != std::string::npos && sets >= 8)
            std::memcpy(&transitions, data.data() + sets - 8, 4);
        if (sets == std::string::npos || transitions != 0)
            return true;
        at = sets - 8;
    }
    data.insert(data.begin() + at, both.begin(), both.end());
    g_PastePrompt = !iconOnly && !textOnly;
    const struct { const char* name; float x; } places[] = { { "selectbutton", 228 }, { "select", 261 }, // (SÉLECTION fits)
        { "pastebutton", 378 }, { "pastetext", 411 }, { "backbutton", 494 }, { "cancel", 527 } };
    for (const auto& p : places) {
        size_t b, en;
        if (LeafItem(data, p.name, b, en))
            SetItemX(data, b, p.x);
    }
    AddScreenItems(data, iconOnly || textOnly ? 1 : 2);
    return true;
}

// A footer's third prompt, X (the room's Ready, its text the port's: ReadyLegend; Public Rooms' Refresh): a copy of
// Back's icon (its icon X, 3) and text after Back's; the prompts spread again: Scroll, Select, X's, Back, with room for
// the longest (Select in the game's other languages, Not Ready).
void XPrompt(std::vector<uint8_t>& data, const std::string& iconName, const std::string& textName, const std::string& textId)
{
    size_t iconBegin, iconEnd, textBegin, textEnd;
    if (!LeafItem(data, "backbutton", iconBegin, iconEnd) || !LeafItem(data, "back", textBegin, textEnd)) {
        LOG_WARN("Online menu: a screen's prompts are not as expected; no prompt for X");
        return;
    }
    std::vector<uint8_t> icon(data.begin() + iconBegin, data.begin() + iconEnd);
    std::vector<uint8_t> text(data.begin() + textBegin, data.begin() + textEnd);
    size_t e = icon.size();
    if (!MenuReplaceString(icon, 0, e, "backbutton", iconName) || icon.size() <= 18 + iconName.size() + 82)
        return;
    icon[18 + iconName.size() + 82] = 3; // X
    e = text.size();
    if (!MenuReplaceString(text, 0, e, "back", textName))
        return;
    e = text.size();
    if (!MenuReplaceString(text, 0, e, "IDS_BACK", textId))
        return;
    std::vector<uint8_t> both = icon;
    both.insert(both.end(), text.begin(), text.end());
    data.insert(data.begin() + textEnd, both.begin(), both.end());
    const struct { std::string name; float x; } places[] = { { "selectbutton", 194 }, { "select", 227 },
        { iconName, 345 }, { textName, 378 }, { "backbutton", 494 }, { "back", 527 } };
    for (const auto& p : places) {
        size_t b, en;
        if (LeafItem(data, p.name, b, en))
            SetItemX(data, b, p.x);
    }
    AddScreenItems(data, 2);
}

// A row without its bar (the game's two blue strokes, its only child): a header, not something to choose.
void RemoveRowBar(std::vector<uint8_t>& data, const char* name)
{
    size_t begin, end;
    if (!MenuRowBlock(data, name, begin, end))
        return;
    const size_t bar = MenuFind(data, MenuString("screenItem"), begin + 1, end);
    uint32_t children = 0;
    if (bar == std::string::npos)
        return;
    std::memcpy(&children, data.data() + bar - 4, 4);
    if (children != 1) {
        LOG_WARN("Online menu: the row %s is not as expected; its bar kept", name);
        return;
    }
    children = 0;
    std::memcpy(data.data() + bar - 4, &children, 4);
    data.erase(data.begin() + bar, data.begin() + end - 4); // (the row's own last word, after its children, kept)
}

bool GenerateScreens(const std::string& lowerName, std::vector<uint8_t>& data)
{
    if (lowerName == kSettingsFileName)
        return BuildSettingsScreen(data, kScreenNames[kSettingsScreen], Rows(kSettingsScreen), "IDS_PORT_ONLINE_SETTINGS",
            "OnlineValue", "OnlineButton");
    if (lowerName == kPublicFileName) // opened on the first room (the status row above it is never the cursor's)
    {
        if (!BuildSettingsScreen(data, kScreenNames[kPublicScreen], Rows(kPublicScreen), "IDS_PORT_PUBLIC_TITLE",
                "OnlineValue", "OnlineButton", kRowDefs[kPub0].name))
            return false;
        RemoveRowBar(data, kRowDefs[kPubStatus].name);
        XPrompt(data, "refreshbutton", "refreshtext", "IDS_PORT_LEGEND_REFRESH");
        return true;
    }
    if (lowerName == kRoomFileName) {
        if (!BuildSettingsScreen(data, kScreenNames[kRoom], Rows(kRoom), "IDS_PORT_ROOM_TITLE", "OnlineValue",
                "OnlineButton", kRowDefs[kCode].name))
            return false;
        RemoveRowBar(data, kRowDefs[kGap].name);
        XPrompt(data, "readybutton", "readytext", "IDS_PORT_LEGEND_READY");
        return true;
    }
    if (lowerName == kRoomSettingsFileName)
        return BuildSettingsScreen(data, kScreenNames[kRoomSettingsScreen], Rows(kRoomSettingsScreen),
            "IDS_PORT_SETTINGS_TITLE", "OnlineValue", "OnlineButton");
    if (lowerName == kCodeFile)
        return BuildCodeScreen(data);
    return false;
}

// Diagnostics while online: the Versus select's events and the pad each comes from (JediList, vtable 0x5D68B8 slot 4,
// 0x2D54A0: thiscall (event, pad); player 1's pad is [[0x7F33F0]+0x414], the others' events go to player 2).
static GAME_VA(kJediListVtable, 0x005D68B8);
static GAME_VA(kJediListEvent, 0x002D54A0);
char __fastcall JediListEvent(uint8_t* list, void*, int event, int pad)
{
    if (event == kB) { // online, no way back from the fighters' select (the match is on: the room's Back leaves it)
        const net::OnlineStatusInfo s = net::OnlineStatus();
        if (s.matchOn && s.phase != net::OnlinePhase::Ended && s.phase != net::OnlinePhase::Off)
            return 1;
    }
    static int logged = 0;
    if (net::OnlineActive() && logged < 300) {
        ++logged;
        int p1 = -1;
        if (uint8_t* shellState = *reinterpret_cast<uint8_t**>(uintptr_t(Va(0x007F33F0))))
            p1 = *reinterpret_cast<int*>(shellState + 0x414);
        LOG_INFO("Online menu: select event 0x%X from pad %d (player 1's pad %d)", event, pad, p1);
    }
    return reinterpret_cast<char(__fastcall*)(uint8_t*, void*, int, int)>(uintptr_t(kJediListEvent))(list, nullptr,
        event, pad);
}

bool SlotIs(uint32_t vtable, int slot, uint32_t function)
{
    return *reinterpret_cast<const uint32_t*>(uintptr_t(vtable + 4 * slot)) == function;
}

} // namespace

void OnlineOpenCodeKeyboard()
{
    OpenKeyboard(KeyboardFor::Code);
}

bool GamePlayShown()
{
    return HudItemAlpha() > 0.5f && !VoteRowsShown() && (!BootIsVersusDuel() || VersusRoundState() == 4);
}

float GameHudAlpha()
{
    const float alpha = HudItemAlpha();
    static int logged = 0;
    static float last = -2.0f;
    if (alpha != last && logged < 40) { // (the fades' steps, the first ones)
        ++logged;
        LOG_INFO("Online HUD: the game's HUD alpha %.2f", alpha);
    }
    last = alpha;
    return alpha < 0 ? 1.0f : alpha;
}

bool OnlinePastePromptBuilt()
{
    return g_PastePrompt;
}

bool OnlineCodeKeyboardShown()
{
    return g_CodeKeyboardAt && GetTickCount64() - g_CodeKeyboardAt < 250;
}

bool OnlineRehost(bool notice, const std::string& why)
{
    const bool left = why.find("left") != std::string::npos;
    LOG_INFO("Online menu: the guest gone (%s): the room opened again", why.c_str());
    if (!net::OnlineHost()) // (the room's settings are kept: its name, Public, the mode)
        return OnlineShowLost(why);
    g_RoomNotice = !notice ? std::string() : left ? T("The other player left the room.") :
        T("The connection to the other player was lost.");
    if (LastShellScreen() == MenuKey(kScreenNames[kRoom]))
        return true;
    return GoToShellScreen(kScreenNames[kRoom]);
}

bool OnlineShowLost(const std::string& why)
{
    const bool left = why.find("left") != std::string::npos;
    const bool otherIdle = why.find("other player was removed") != std::string::npos;
    const bool idle = !otherIdle && why.find("inactivity") != std::string::npos;
    const bool closed = left && !net::OnlineStatus().host; // the guest: its host left (the room is no more)
    SetMenuText("IDS_PORT_LOST_TEXT", otherIdle ? Tw("The other player was removed from the room for inactivity.") :
        idle ? Tw("You were removed from the room after five minutes without any action.") :
        closed ? Tw("The host closed the room.") :
        left ? Tw("The other player left the room.") : Tw("The connection to the other player was lost."));
    SetMenuText("IDS_PORT_LOST_TITLE", idle ? Tw("Removed from the Room") : closed ? Tw("Room Closed") : Tw("Connection Lost"));
    g_LostPopup = true; // shown by the Online row once the main menu is up (MainButtonDraw)
    if (LastShellScreen() == MenuKey(kScreenNames[kOnline]))
        return true;
    return GoToShellScreen(kScreenNames[kOnline]);
}

bool OnlineStartVersus()
{
    return GoToVersusSelect();
}

bool OnlineFollowsScreen(uint32_t key)
{
    if (LeaveAsked())
        return false; // the guest is asked whether to leave the room: it follows once it stays
    if (key == MenuKey(kScreenNames[kRoom]) && (LastShellScreen() == MenuKey(kScreenNames[kRoomSettingsScreen]) ||
                                                 LastShellScreen() == MenuKey(kCodeScreen)))
        return false; // the guest looks at the room's settings: it stays there while the host is in the room
    return key == MenuKey(kScreenNames[kRoom]) || key == MenuKey("select_jedi") || key == 0x8DC51DC9u ||
        key == MenuKey("select_arena") || key == MenuKey("select_challenge");
}

bool OnlineGoToScreen(uint32_t key)
{
    if (key == MenuKey(kScreenNames[kRoom]))
        return GoToShellScreen(kScreenNames[kRoom]);
    if (key == MenuKey("select_jedi") || key == 0x8DC51DC9u)
        return GoToVersusSelect();
    if (key == MenuKey("select_arena"))
        return GoToShellScreen("select_arena");
    if (key == MenuKey("select_challenge"))
        return GoToCoopSelect();
    return false;
}

// --- The main menu's Online submenu ----------------------------------------------------------------------------------
// Its entries are MainMenuSwitchScreenButtons (vtable 0x5D5580; slot 4, 0x2CBEC0: thiscall (event, value), 0x23 A):
// their A is the port's (Host Game makes the room, Join Game opens the code keyboard, Public Rooms, Online Settings).
// The Online row (a MainMenuButton, vtable 0x5D5410; slot 3, 0x2CC550, its draw: thiscall (value)) shows the game's
// popup pending once the main menu is up (the other player gone, the connection lost), as its owner.
static GAME_VA(kSwitchVtable, 0x005D5580);
static GAME_VA(kSwitchEvent, 0x002CBEC0);
static GAME_VA(kMainButtonVtable, 0x005D5410);
static GAME_VA(kMainButtonDraw, 0x002CC550);
uint32_t g_PrevSwitchEvent = kSwitchEvent, g_PrevMainButtonDraw = kMainButtonDraw; // the slots as they were
uint32_t g_PrevMainButtonEvent = 0;

uint32_t ItemKey(uint8_t* handler)
{
    const uint8_t* item = handler ? *reinterpret_cast<uint8_t* const*>(handler + 8) : nullptr;
    return item ? *reinterpret_cast<const uint32_t*>(item + 4) : 0;
}


// The Yes/No popup's answer to a value row (its owner): a public room joined; else the settings control's own.
static GAME_VA(kControlYes, 0x002D7C60);
static GAME_VA(kControlNo, 0x002D7B80);

void __fastcall PopupYes(uint8_t* handler, void*)
{
    if (g_PendingJoin.empty()) {
        reinterpret_cast<void(__fastcall*)(uint8_t*, void*)>(uintptr_t(kControlYes))(handler, nullptr);
        return;
    }
    const std::string code = g_PendingJoin;
    g_PendingJoin.clear();
    g_Typed = code.substr(0, 5) + "-" + code.substr(5, 5) + "-" + code.substr(10);
    g_Note.clear();
    LOG_INFO("Online menu: joining the public room %s", g_Typed.c_str());
    if (net::OnlineJoin(code)) // the game's popup here while joining (both games then restart, to the room)
        g_JoinNotice = g_JoinWatch = true;
    else
        ShowNotice(handler, PlayerReason(net::OnlineStatus().message, N_("The room could not be joined.")));
}

void __fastcall PopupNo(uint8_t* handler, void*)
{
    if (!g_PendingJoin.empty()) {
        g_PendingJoin.clear();
        return;
    }
    reinterpret_cast<void(__fastcall*)(uint8_t*, void*)>(uintptr_t(kControlNo))(handler, nullptr);
}

// Online play needs a saved game: the message in its place.
constexpr const char* kSaveFirst = N_("Create a save in the game first to play online.");
std::wstring g_StartSave;           // the saved game chosen for it (empty: none)
const char* g_StartHint = nullptr;  // the player's own choice is waited for

int SaveCount()
{
    return g_StartSave.empty() ? int(ListSavedGames(kernel::SaveDrivePath()).size()) : 1;
}

// A choice of the main menu's that leads to online play, without a saved game: the message (true: nothing is to open).
bool SaveNeeded(uint8_t* handler)
{
    if (!Idle(net::OnlineStatus()) || SaveCount())
        return false;
    LOG_INFO("Online menu: no saved game: nothing opened");
    HandlerSound(handler, kChosenSound);
    ShowNotice(handler, T(kSaveFirst));
    return true;
}

char __fastcall MainButtonEvent(uint8_t* handler, void*, int event, int value)
{
    if (NoticeTakes(event, value)) // the main menu's rows: a notice over it closes first
        return 1;
    // the Online row without a saved game: its submenu stays closed
    if (event == kChosen && ItemKey(handler) == MenuKey(kRowName) && SaveNeeded(handler))
        return 1;
    return reinterpret_cast<ItemEventFn>(uintptr_t(g_PrevMainButtonEvent))(handler, nullptr, event, value);
}

char __fastcall SwitchEvent(uint8_t* handler, void*, int event, int value)
{
    if (NoticeTakes(event, value))
        return 1;
    // The entries' screens are opened by the game's own choice (as Versus's: the main menu then closes the submenu
    // when it is left), after what each needs first.
    if (event == kChosen) {
        const uint32_t key = ItemKey(handler);
        // (the Online row asks for a saved game already: here for one deleted since the submenu opened)
        if ((key == MenuKey("mmonlinehost") || key == MenuKey("mmonlinejoin") || key == MenuKey("mmonlinepublic")) &&
            SaveNeeded(handler))
            return 1;
        if (key == MenuKey("mmonlinehost")) {
            LOG_INFO("Online menu: Host Game's settings");
            OpenHostForm();
            UpdateTexts();
        }
        if (key == MenuKey("mmonlinejoin")) {
            LOG_INFO("Online menu: Join Game");
            PrepareKeyboard(KeyboardFor::Code);
        }
        if (key == MenuKey("mmonlinepublic")) { // the list from its first room
            g_PubOffset = g_PubCursor = 0;
            g_PubSelected.clear();
            net::LobbyWantList();
        }
    }
    return reinterpret_cast<ItemEventFn>(uintptr_t(g_PrevSwitchEvent))(handler, nullptr, event, value);
}

// --- A room to join from the start (--join) --------------------------------------------------------------------------
// The game's own way to its main menu, by its own buttons: the title's Start, the New Game / Load screen's Load (where
// the game puts the cursor when there is a save), the save list's save, the main menu. The player's save must be the one
// loaded: with several, or none, the presses stop and the player goes on by hand; the join waits for the main menu.
constexpr uint32_t kStartScreen = 0xB516E970;    // New Game, Load Game, Quit Game (after the title)
constexpr uint32_t kSaveListScreen = 0x30174DDB; // the saves
std::string g_StartJoin;            // the code (empty: none, or done)
bool g_StartJoinWatch = false;      // joined from the main menu: its popups there
int g_StartJoinBoots = 0;           // the game's starts since (the join belongs to the first)
int g_StartPresses = 0;             // on the screen the presses are at
uint32_t g_StartPressScreen = 0;
ULONGLONG g_StartPressAt = 0, g_StartMenuAt = 0;
ULONGLONG g_MainMenuAt = 0;         // the main menu last drawn

// The join is asked, or given up: the player's saved games are all there again.
void EndStartJoin()
{
    g_StartJoin.clear();
    g_StartSave.clear();
    g_StartHint = nullptr;
    kernel::ShowOnlySave(std::wstring());
}

// The main menu's Online row, each frame it is drawn: the join, once the menu has settled, then its popups.
void StartJoinAtMenu(uint8_t* handler)
{
    if (!g_StartJoin.empty()) {
        const ULONGLONG now = GetTickCount64();
        if (!g_StartMenuAt)
            g_StartMenuAt = now;
        if (now - g_StartMenuAt < 1000)
            return;
        const std::string code = g_StartJoin;
        EndStartJoin();
        if (!SaveCount()) {
            LOG_INFO("Online menu: no saved game: the room is not joined");
            ShowNotice(handler, T(kSaveFirst));
            return;
        }
        net::Endpoint a, b;
        if (!net::ReadRoomCode(code, 0, a, b)) {
            LOG_INFO("Online menu: the room code to join at the start is not right");
            ShowNotice(handler, T("This room code is not right."));
            return;
        }
        if (!Idle(net::OnlineStatus()))
            return;
        g_Typed = code.substr(0, 5) + "-" + code.substr(5, 5) + "-" + code.substr(10);
        g_Note.clear();
        g_PendingJoinName.clear();
        LOG_INFO("Online menu: joining %s, asked at the start", g_Typed.c_str());
        if (net::OnlineJoin(code))
            g_JoinNotice = g_JoinWatch = g_StartJoinWatch = true;
        else
            ShowNotice(handler, PlayerReason(net::OnlineStatus().message, N_("The room could not be joined.")));
        return;
    }
    if (g_StartJoinWatch) {
        ShowRoomNotice(handler);
        g_StartJoinWatch = g_JoinWatch;
    }
}

char __fastcall MainButtonDraw(uint8_t* handler, void*, uint32_t value)
{
    // (0: a game started at its main menu, after a match, has switched to no screen yet)
    const bool onlineRow = ItemKey(handler) == MenuKey(kRowName) &&
        (LastShellScreen() == MenuKey(kScreenNames[kOnline]) || LastShellScreen() == 0);
    if (onlineRow)
        g_MainMenuAt = GetTickCount64();
    if ((g_StartJoinWatch || !g_StartJoin.empty()) && onlineRow)
        StartJoinAtMenu(handler);
    if (g_LostPopup && onlineRow) {
        g_LostPopup = false;
        ShowPopup(handler, "IDS_PORT_LOST_TITLE", "IDS_PORT_LOST_TEXT");
    }
    if (LastShellScreen() != MenuKey("select_challenge"))
        CoopAllUnlocked(false);
    return reinterpret_cast<DrawFn>(uintptr_t(g_PrevMainButtonDraw))(handler, nullptr, value);
}

void OnlineJoinAtStart(const std::wstring& code, const std::wstring& save)
{
    EndStartJoin();
    for (wchar_t w : code) { // (letters and digits, in capitals; a code that is not right is said at the main menu)
        if (w >= L'a' && w <= L'z')
            w = wchar_t(w - L'a' + L'A');
        if (((w >= L'A' && w <= L'Z') || (w >= L'0' && w <= L'9')) && g_StartJoin.size() < 32)
            g_StartJoin += char(w);
    }
    if (g_StartJoin.empty())
        g_StartJoin = "?";
    g_StartJoinBoots = 0;
    if (SavedGameFolderName(save)) {
        const std::vector<SavedGame> saves = ListSavedGames(kernel::SaveDrivePath());
        if (std::any_of(saves.begin(), saves.end(), [&](const SavedGame& s) { return _wcsicmp(s.folder.c_str(), save.c_str()) == 0; })) {
            g_StartSave = save;
            kernel::ShowOnlySave(save);
        }
    }
    if (!save.empty() && g_StartSave.empty())
        LOG_WARN("Online menu: the saved game chosen is not there: the player's own choice");
    LOG_INFO("Online menu: a room to join once the main menu is up (%s)", g_StartJoin.c_str());
}

const char* OnlineJoinHint()
{
    const bool waiting = g_StartHint && !g_StartJoin.empty() && g_StartJoinBoots <= 1 && GetTickCount64() - g_MainMenuAt >= 500;
    return waiting ? T(g_StartHint) : nullptr;
}

const char* OnlineConnect(const std::string& code)
{
    const net::OnlineStatusInfo s = net::OnlineStatus();
    if (!Idle(s))
        return "You are already in a room: /disconnect leaves it.";
    net::Endpoint a, b;
    if (!net::ReadRoomCode(code, 0, a, b))
        return "This room code is not right.";
    if (s.leaving)
        return "Not now: try again in a moment.";
    if (InLevel() || PlayerObject()) // (the mission's progress would be lost)
        return "Go back to the main menu first.";
    const uint32_t screen = LastShellScreen();
    const bool beforeMenu = screen == 0 || screen == kStartScreen || screen == kSaveListScreen; // gone through as --join does
    if (!beforeMenu && screen != MenuKey(kScreenNames[kOnline]) && !GoToShellScreen(kScreenNames[kOnline]))
        return "Go back to the main menu first.";
    OnlineJoinAtStart(WideText(code));
    g_StartMenuAt = 0;
    return nullptr;
}

// The menus' sounds, whichever handler asks: the game's function goes to the menu system that is up, the front end's or
// a level's, and plays its sound of that number (2: "ui_mainBack" in both). Called without a handler, which it does not
// look at; it does not check that the system is there.
static GAME_VA(kPlayMenuSound, 0x002C4860);
static GAME_VA(kLevelMenusOn, 0x00650C00);
static GAME_VA(kShellMenus, 0x007F637C);
static GAME_VA(kLevelMenus, 0x007F03B4);

bool PlayMenuBackSound()
{
    constexpr int kBackSound = 2;
    constexpr uint32_t kIsMenus = 0x40000; // +0xC, the flag the game looks for itself
    __try {
        const bool level = *reinterpret_cast<const uint32_t*>(uintptr_t(kLevelMenusOn)) != 0;
        const uint8_t* menus = *reinterpret_cast<uint8_t* const*>(uintptr_t(level ? kLevelMenus : kShellMenus));
        if (!menus || !(*reinterpret_cast<const uint32_t*>(menus + 0xC) & kIsMenus))
            return false;
        reinterpret_cast<void(__fastcall*)(void*, void*, int)>(uintptr_t(kPlayMenuSound))(nullptr, nullptr, kBackSound);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

const char* OnlineDisconnect()
{
    const net::OnlineStatusInfo s = net::OnlineStatus();
    if (Idle(s))
        return "You are not in a room.";
    LOG_INFO("Online menu: /disconnect");
    g_Note.clear();
    g_CopiedAt = 0;
    net::OnlineLeave(); // in a match the game goes back to its main menu
    if (!s.matchOn)
        GoToShellScreen(kScreenNames[kOnline]);
    return nullptr;
}

void OnlineJoinAtStartFrame()
{
    if (g_StartJoin.empty() || g_StartJoinBoots > 1 || GetTickCount64() - g_MainMenuAt < 500)
        return;
    const uint32_t screen = LastShellScreen();
    const char* button = screen == 0 ? "Start" : screen == kStartScreen || screen == kSaveListScreen ? "A" : nullptr;
    const ULONGLONG now = GetTickCount64();
    if (screen != g_StartPressScreen || !g_StartPressAt) {
        g_StartPressScreen = screen;
        g_StartPressAt = now;
        g_StartPresses = 0;
        return;
    }
    // Start again every second until the title takes it (the movies before it, skipped too); A once the screen has come
    // in, and once more should it have been missed.
    if (!button || now - g_StartPressAt < (screen == 0 ? 1000u : g_StartPresses ? 4000u : 1200u) ||
        g_StartPresses >= (screen == 0 ? 60 : 2))
        return;
    if (screen != 0 && !g_StartPresses) {
        const int saves = SaveCount();
        if (saves == 0 || (saves > 1 && screen == kSaveListScreen)) {
            LOG_INFO("Online menu: %d saves: the player's own choice, the room after it", saves);
            g_StartHint = saves ? N_("Choose your save to join the room") : kSaveFirst;
            g_StartPresses = 2;
            return;
        }
    }
    g_StartPressAt = now;
    ++g_StartPresses;
    input::ScriptButtons(button, 0.15);
}

void PatchMainMenuOnline(std::vector<uint8_t>& data)
{
    std::vector<uint8_t> copy = data;
    if (!PatchRows(copy))
        return;
    std::vector<uint8_t> withPopup = copy;
    if (AddMainMenuPopup(withPopup))
        copy.swap(withPopup);
    else
        LOG_WARN("Online menu: no popup of the game's on the main menu");
    data.swap(copy);
}

namespace {

// --- Cooperative online: the mission's Restart and Quit as the two players' vote ---------------------------------------
// The pause screen's Restart and Quit rows (its game_over child's too: RESTART MISSION, QUIT MISSION) are items of the
// classes Restart (vtable 0x5CFE38) and Quit (0x5CFC78): their slot 4 (0x2B3F20, 0x2B3DE0) takes A (0x23) to their
// confirmation or, at a game over, straight to their slot 8 (0x2B0F90: the mission again; 0x2B0E10: out of it). Online
// in a Cooperative mission, A there is a vote (net::OnlineCoopVote: the host's game counts both players' pads, its pad
// [shell+0x418] player 2's); the outcome is carried out on both games through those slots 8 (the host's as it
// decides, the guest's as the host's comes). Each row shows the players who chose it: the game's box, lit, and their
// name beside it; at a game over the rule and the time left to vote under the rows. All in the help line's text
// (HelpLine: the game's own drawer, its scale and colour).
static GAME_VA(kRestartVtable, 0x005CFE38);
static GAME_VA(kQuitVtable, 0x005CFC78);
constexpr float kVoteColumn = 352.0f, kVoteColumnStep = 143.0f; // the voters' column (the menus' 640 x 480)
static GAME_VA(kRestartEvent, 0x002B3F20);
static GAME_VA(kQuitEvent, 0x002B3DE0);
static GAME_VA(kRowDraw, 0x002B1D10);
static GAME_VA(kRestartGo, 0x002B0F90);
static GAME_VA(kQuitGo, 0x002B0E10);
constexpr uint32_t kGameOverChild = 0x45D00363; // the pause screen's game_over child, as the front end switches to it
uint8_t* g_VoteRows[2] = {};          // the Restart and Quit rows drawn last (their handlers)
float g_VoteRowY[2] = { -1, -1 }, g_VoteRowX = 0, g_VoteRowAlpha = 1.0f; // (their alpha: the screen's fades)
ULONGLONG g_VoteRowsAt = 0;           // when they were last drawn
bool g_VoteCarried = false;           // the outcome carried out (once, until the rows go)

// The pause screen asks whether a pad may work it (its vtable 0x5CAA40's slot 11, 0x2A7720, thiscall (event, pad)):
// the shell's player 1 pad ([shell+0x414]), player 2's ([shell+0x418]) when a two-player flag is set, and at the game
// over player 1's alone. Online in a Cooperative mission each game's own player works it alone, with their own cursor
// (the host's port 0, the guest's port 1: both pads reach both games); each vote goes to the host (net::OnlineCoopVote).
static GAME_VA(kPauseVtable, 0x005CAA40);
static GAME_VA(kPauseTakes, 0x002A7720);
uint32_t g_PrevPauseTakes = 0;
bool g_LocalPortKnown = false;
int g_LocalPort = 0;

bool CoopOnline()
{
    const net::OnlineStatusInfo s = net::OnlineStatus();
    return s.matchOn && s.room.mode == 1 && s.phase != net::OnlinePhase::Ended && s.phase != net::OnlinePhase::Off;
}

char __fastcall PauseTakes(uint8_t* self, void*, int event, int pad)
{
    if (CoopOnline()) {
        const int local = net::OnlineStatus().host ? 0 : 1;
        if (!g_LocalPortKnown || g_LocalPort != local) {
            g_LocalPortKnown = true;
            g_LocalPort = local;
            LOG_INFO("Online menu: the pause screen works from this game's own pad (port %d)", local);
        }
        return pad == local ? 1 : 0;
    }
    return reinterpret_cast<char(__fastcall*)(uint8_t*, void*, int, int)>(uintptr_t(g_PrevPauseTakes))(self, nullptr,
        event, pad);
}

// A vote's row: the pause screen's "restart" or "quit" (its "continue" is a Restart item too: left to the game).
int VoteRowOf(uint8_t* handler)
{
    const uint32_t key = ItemKey(handler);
    return key == MenuKey("restart") ? 0 : key == MenuKey("quit") ? 1 : -1;
}

bool VoteRowsShown()
{
    return GetTickCount64() - g_VoteRowsAt <= 200 && g_VoteRowY[0] >= 0 && g_VoteRowY[1] >= 0;
}

char __fastcall VoteRowEvent(uint8_t* handler, void*, int event, int pad)
{
    const bool restart = *reinterpret_cast<const uint32_t*>(handler) == kRestartVtable;
    const uint32_t original = restart ? kRestartEvent : kQuitEvent;
    if (event != kChosen || VoteRowOf(handler) < 0 || !CoopOnline())
        return reinterpret_cast<ItemEventFn>(uintptr_t(original))(handler, nullptr, event, pad);
    (void)pad; // (the pause screen takes this game's own pad alone: PauseTakes)
    const int player = net::OnlineStatus().host ? 0 : 1;
    net::OnlineCoopVote(player, restart ? net::CoopVote::Retry : net::CoopVote::Quit);
    HandlerSound(handler, kReadySound);
    return 1;
}

void CarryOut(net::CoopVote outcome)
{
    uint8_t* row = g_VoteRows[outcome == net::CoopVote::Retry ? 0 : 1];
    if (!row)
        return;
    g_VoteCarried = true;
    LOG_INFO("Online menu: the vote carried out here: %s", outcome == net::CoopVote::Retry ? "Restart" : "Quit");
    __try {
        reinterpret_cast<void(__fastcall*)(uint8_t*, void*)>(uintptr_t(outcome == net::CoopVote::Retry ? kRestartGo :
            kQuitGo))(row, nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        LOG_WARN("Online menu: the vote's outcome could not be carried out");
    }
}

char __fastcall VoteRowDraw(uint8_t* handler, void*, uint32_t value)
{
    const char result = reinterpret_cast<DrawFn>(uintptr_t(kRowDraw))(handler, nullptr, value);
    if (VoteRowOf(handler) < 0)
        return result;
    if (!CoopOnline())
        return result;
    const int which = VoteRowOf(handler);
    const bool restart = which == 0;
    const ULONGLONG now = GetTickCount64();
    if (now - g_VoteRowsAt > 600) { // the rows up again: a new vote
        g_VoteCarried = false;
        g_VoteRows[0] = g_VoteRows[1] = nullptr;
        g_VoteRowY[0] = g_VoteRowY[1] = -1;
    }
    g_VoteRowsAt = now;
    g_VoteRows[which] = handler;
    float x = 0, y = 0;
    if (ItemPlace(handler, x, y)) {
        g_VoteRowY[which] = y;
        g_VoteRowX = x;
    }
    if (const uint8_t* item = *reinterpret_cast<uint8_t* const*>(handler + 8)) { // its alpha (+0x97), as the screen fades
        g_VoteRowAlpha = std::clamp(float(item[0x97]) / 255.0f, 0.0f, 1.0f);
        static int logged = 0;
        if (logged++ < 3)
            LOG_INFO("Online menu: the vote's row alpha %u", unsigned(item[0x97]));
    }
    // the players who chose this row: the game's box, lit, in their column right of the rows
    const net::OnlineStatusInfo s = net::OnlineStatus();
    for (int p = 0; p < 2; ++p)
        if (s.coopVotes[p] == uint8_t(restart ? net::CoopVote::Retry : net::CoopVote::Quit) && g_VoteRowY[which] >= 0) {
            const bool both = s.coopVotes[0] == s.coopVotes[1]; // (one alone has the row's whole width)
            const float bx = kVoteColumn + (both ? kVoteColumnStep * float(p) : 0.0f), by = g_VoteRowY[which] + 1.0f;
            DrawPicture(kBoxOn, bx, by, bx + 20.0f, by + 20.0f, 1.0f, g_VoteRowAlpha);
            const std::string& name = (p == 0) == s.host ? s.localName : s.remoteName;
            const float right = both && p == 0 ? kVoteColumn + kVoteColumnStep - 6.0f : 632.0f;
            MenuTextAt(handler, bx + 26.0f, by, FitText(name, right - bx - 26.0f, kHelpScale), kTextBlue, kHelpScale);
        }
    if (!restart && s.coopVoteSeconds >= 0 && !s.coopVoteDecided && g_VoteRowY[1] >= 0) {
        constexpr float kLeft = 155.0f; // (the rows' own)
        const std::string lines[2] = { T("Restart needs both players."),
            Tf("Back to the room in {0} s.", { std::to_string(s.coopVoteSeconds) }) };
        for (int i = 0; i < 2; ++i) // (20 apart, as the help lines)
            MenuTextAt(handler, kLeft, g_VoteRowY[1] + 36.0f + 20.0f * float(i),
                FitText(lines[i], 640.0f - kLeft - 12.0f, kHelpScale), kTextBlue, kHelpScale);
    }
    if (restart) { // once a frame: the vote's turn (its outcome carried out here once)
        const bool gameOver = LastShellChildScreen() == kGameOverChild;
        const net::CoopVote outcome = net::OnlineCoopVoteFrame(gameOver);
        if (outcome != net::CoopVote::None && !g_VoteCarried && g_VoteRows[0] && g_VoteRows[1])
            CarryOut(outcome);
    }
    return result;
}

// Cooperative online: the missions' select (ChallengeList, vtable 0x5D6680, its slot 4 0x2D2FC0 takes A 0x23 and
// Start 0x25 to start the mission) is the host's: the guest's game follows the host's choice (its launch), its own A
// and Start refused (its own start would wait for the host's launch that is not coming: an endless loading).
static GAME_VA(kChallengeVtable, 0x005D6680);
static GAME_VA(kChallengeEvent, 0x002D2FC0);

char __fastcall ChallengeEvent(uint8_t* handler, void*, int event, int pad)
{
    if (CoopOnline()) {
        const bool host = net::OnlineStatus().host;
        // Both pads reach both games (the host's port 0, the guest's port 1). The host's select takes the host's pad
        // alone, without its way back (B: the match is on); the guest's follows the host's cursor (the host's pad's
        // left and right) and takes nothing else (its choice, its way back, the briefing: the host's to make).
        const bool scroll = event >= 0x1D && event <= 0x20;
        const bool refused = host ? (pad != 0 || event == kB) : !(pad == 0 && scroll);
        if (refused) {
            static int logged = 0;
            if (logged++ < 8)
                LOG_INFO("Online menu: a press on the %s's missions' select refused (event 0x%X, pad %d)",
                    host ? "host" : "guest", event, pad);
            if (pad == (host ? 0 : 1) && (event == kChosen || event == 0x25))
                HandlerSound(handler, kRefusedSound);
            return 1;
        }
    }
    return reinterpret_cast<ItemEventFn>(uintptr_t(kChallengeEvent))(handler, nullptr, event, pad);
}

// Online, the selects have no way back (the match is on: the room's Back alone leaves it) and the arena's no Rounds
// (Room Settings' Rounds to Win): Versus's fighters' select (JediList, vtable 0x5D68B8) and arena select (ArenaList,
// 0x5D63D8: its B 0x26 and its Rounds popup 0x2B) refuse them, and the three selects' prompts for them are out of
// sight (each list's slot 3, thiscall (value), every frame while its screen is up; given back offline).
static GAME_VA(kArenaListVtable, 0x005D63D8);
static GAME_VA(kArenaListEvent, 0x002D1EC0);
static GAME_VA(kListFrameChallenge, 0x002C68F0);
static GAME_VA(kListFrameArena, 0x002D26C0);
static GAME_VA(kListFrameJedi, 0x002D56F0);
constexpr int kRoundsPopup = 0x2B;
// What each slot held when hooked (the game's, or another of the port's hooks: the Versus select's slot 3 is
// frontend.cpp's), called on.
uint32_t g_NextChallengeFrame = kListFrameChallenge, g_NextJediFrame = kListFrameJedi, g_NextArenaFrame = kListFrameArena,
         g_NextArenaEvent = kArenaListEvent;

bool OnlineMatchScreens()
{
    const net::OnlineStatusInfo s = net::OnlineStatus();
    return s.matchOn && s.phase != net::OnlinePhase::Ended && s.phase != net::OnlinePhase::Off;
}

// The arena select's Rounds prompt's text is not its footer item alone (the screen has two items named "rounds": the
// footer's and the Rounds popup's, and the list writes it): in an online match the text itself is none.
uint32_t RoundsTextRedirect(uint32_t key)
{
    static const uint32_t rounds = MenuKey("IDS_ROUNDS"), nothing = MenuKey("IDS_PORT_NOTHING");
    return key == rounds && OnlineMatchScreens() ? nothing : key;
}

char __fastcall ArenaListEvent(uint8_t* list, void*, int event, int pad)
{
    if (OnlineMatchScreens() && (event == kB || event == kRoundsPopup)) {
        static int logged = 0;
        if (logged++ < 8)
            LOG_INFO("Online menu: the arena select's %s refused (online)", event == kB ? "Back" : "Rounds");
        return 1;
    }
    return reinterpret_cast<ItemEventFn>(uintptr_t(g_NextArenaEvent))(list, nullptr, event, pad);
}

// (a prompt's text also emptied while it is put away: the arena select's Rounds is laid out again by its list each
// frame, as the round count moves, and showed through)
void SelectPrompts(uint8_t* handler, int firstSlot, const char* const* names, int count)
{
    static const wchar_t kNothing[] = L"";
    static const void* ownText[16] = {};
    const bool shown = !OnlineMatchScreens();
    for (int i = 0; i < count; ++i) {
        const int slot = firstSlot + i;
        ShowItem(handler, slot, names[i], shown);
        uint8_t* item = g_HiddenItems[slot].item;
        if (!item || std::strstr(names[i], "button"))
            continue;
        __try {
            const void** text = reinterpret_cast<const void**>(item + 0x44);
            if (!shown && *text != kNothing) {
                ownText[slot] = *text;
                *text = kNothing;
            } else if (shown && *text == kNothing && ownText[slot]) {
                *text = ownText[slot];
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
}

uint32_t __fastcall ChallengeListFrame(uint8_t* list, void*, uint32_t value)
{
    static const char* const kBefore[] = { "backbutton", "back" };
    SelectPrompts(list, 6, kBefore, 2); // (before its frame too: what it draws)
    const uint32_t r = reinterpret_cast<uint32_t(__fastcall*)(uint8_t*, void*, uint32_t)>(uintptr_t(g_NextChallengeFrame))(
        list, nullptr, value);
    static const char* const kNames[] = { "backbutton", "back" };
    SelectPrompts(list, 6, kNames, 2);
    return r;
}

uint32_t __fastcall JediListFrame(uint8_t* list, void*, uint32_t value)
{
    static const char* const kBefore[] = { "backbutton", "back" };
    SelectPrompts(list, 8, kBefore, 2);
    const uint32_t r = reinterpret_cast<uint32_t(__fastcall*)(uint8_t*, void*, uint32_t)>(uintptr_t(g_NextJediFrame))(
        list, nullptr, value);
    static const char* const kNames[] = { "backbutton", "back" };
    SelectPrompts(list, 8, kNames, 2);
    return r;
}

uint32_t __fastcall ArenaListFrame(uint8_t* list, void*, uint32_t value)
{
    static const char* const kBefore[] = { "backbutton", "back", "roundsbutton", "rounds" };
    SelectPrompts(list, 10, kBefore, 4);
    const uint32_t r = reinterpret_cast<uint32_t(__fastcall*)(uint8_t*, void*, uint32_t)>(uintptr_t(g_NextArenaFrame))(
        list, nullptr, value);
    static const char* const kNames[] = { "backbutton", "back", "roundsbutton", "rounds" };
    SelectPrompts(list, 10, kNames, 4);
    return r;
}

void InstallVoteRows()
{
    if (SlotIs(kChallengeVtable, 4, kChallengeEvent)) {
        const uint32_t hook = uint32_t(reinterpret_cast<uintptr_t>(&ChallengeEvent));
        PatchBytes(kChallengeVtable + 4 * 4, &hook, 4);
    } else {
        LOG_WARN("Online menu: the missions' select is not as expected; the guest's choice not refused");
    }
    // (each slot's own function, or a hook of the port's already there: called on; hooked once a start)
    const struct { uint32_t vtable; int slot; uint32_t original; void* hook; uint32_t* next; } selects[] = {
        { kChallengeVtable, 3, kListFrameChallenge, reinterpret_cast<void*>(&ChallengeListFrame), &g_NextChallengeFrame },
        { kJediListVtable, 3, kListFrameJedi, reinterpret_cast<void*>(&JediListFrame), &g_NextJediFrame },
        { kArenaListVtable, 3, kListFrameArena, reinterpret_cast<void*>(&ArenaListFrame), &g_NextArenaFrame },
        { kArenaListVtable, 4, kArenaListEvent, reinterpret_cast<void*>(&ArenaListEvent), &g_NextArenaEvent },
    };
    for (const auto& h : selects) {
        const uint32_t hook = uint32_t(reinterpret_cast<uintptr_t>(h.hook));
        const uint32_t now = *reinterpret_cast<const uint32_t*>(uintptr_t(h.vtable + 4 * h.slot));
        if (now == hook)
            continue;
        MEMORY_BASIC_INFORMATION where = {};
        const bool ours = VirtualQuery(reinterpret_cast<const void*>(uintptr_t(now)), &where, sizeof(where)) &&
            where.AllocationBase == GetModuleHandleW(L"core.dll");
        if (now != h.original && !ours) { // (not the game's, nor a function of the port's)
            LOG_WARN("Online menu: a select's slot %d (vtable 0x%08X) is not as expected; left as it is", h.slot, h.vtable);
            continue;
        }
        *h.next = now;
        PatchBytes(h.vtable + 4 * h.slot, &hook, 4);
    }
    if (!SlotIs(kRestartVtable, 4, kRestartEvent) || !SlotIs(kQuitVtable, 4, kQuitEvent) ||
        !SlotIs(kRestartVtable, 3, kRowDraw) || !SlotIs(kQuitVtable, 3, kRowDraw) || !SlotIs(kRestartVtable, 8, kRestartGo) ||
        !SlotIs(kQuitVtable, 8, kQuitGo)) {
        LOG_WARN("Online menu: the pause screen's Restart and Quit are not as expected; no vote online");
        return;
    }
    const uint32_t event = uint32_t(reinterpret_cast<uintptr_t>(&VoteRowEvent));
    const uint32_t draw = uint32_t(reinterpret_cast<uintptr_t>(&VoteRowDraw));
    for (uint32_t vtable : { kRestartVtable, kQuitVtable }) {
        PatchBytes(vtable + 4 * 4, &event, 4);
        PatchBytes(vtable + 4 * 3, &draw, 4);
    }
    g_VoteRows[0] = g_VoteRows[1] = nullptr;
    g_VoteRowsAt = 0;
    g_VoteCarried = false;
    g_LocalPortKnown = false;
    if (SlotIs(kPauseVtable, 11, kPauseTakes)) {
        g_PrevPauseTakes = kPauseTakes;
        const uint32_t takes = uint32_t(reinterpret_cast<uintptr_t>(&PauseTakes));
        PatchBytes(kPauseVtable + 4 * 11, &takes, 4);
    } else {
        LOG_WARN("Online menu: the pause screen's pad test is not as expected; each game's own pad not kept");
    }
}

} // namespace

void InstallOnlineMenu()
{
    if (!g_StartJoin.empty() && ++g_StartJoinBoots > 1) { // the player went elsewhere (a mission): not joined any more
        LOG_INFO("Online menu: the room asked at the start is given up (the game started again)");
        EndStartJoin();
    }
    g_StartJoinWatch = false;
    if (!SlotIs(kCodesKeyboardVtable, kInitSlot, kCodesKeyboardInit) ||
        !SlotIs(kCodesKeyboardVtable, kDrawSlot, kKeyboardDraw) ||
        !SlotIs(kCodesKeyboardVtable, kDoneSlot, kCodesKeyboardDone) ||
        !SlotIs(kCodesKeyboardVtable, kClearSlot, kKeyboardClear) ||
        !SlotIs(kCodesKeyboardVtable, kMakeSlot, kMakeCodesKeyboard) ||
        !SlotIs(kKeyVtables[0], kEventSlot, kKeyEvents[0]) || !SlotIs(kKeyVtables[1], kEventSlot, kKeyEvents[1]) ||
        !SlotIs(kKeyVtables[2], kEventSlot, kKeyEvents[2]) || !SlotIs(kKeyVtables[3], kEventSlot, kKeyEvents[3])) {
        LOG_WARN("Online menu: the code keyboard is not as expected; no Online entry");
        return;
    }
    if (SlotIs(kJediListVtable, 4, kJediListEvent)) {
        const uint32_t hook = uint32_t(reinterpret_cast<uintptr_t>(&JediListEvent));
        PatchBytes(kJediListVtable + 4 * 4, &hook, 4);
    }
    if (*reinterpret_cast<const uint32_t*>(uintptr_t(kVitalsFadeSlot)) == kVitalsFade) { // the HUD's fade (GameHudAlpha)
        const uint32_t hook = uint32_t(reinterpret_cast<uintptr_t>(&VitalsFade));
        PatchBytes(kVitalsFadeSlot, &hook, 4);
    } else {
        LOG_WARN("Online menu: the HUD's vitals are not as expected; the duel's names do not fade with it");
    }
    if (*reinterpret_cast<const uint32_t*>(uintptr_t(kVitalsDrawSlot)) == kVitalsDraw) { // the names and the clock
        const uint32_t hook = uint32_t(reinterpret_cast<uintptr_t>(&VitalsDraw));
        PatchBytes(kVitalsDrawSlot, &hook, 4);
    } else {
        LOG_WARN("Online menu: the HUD's vitals are not as expected; no names nor clock in a match");
    }
    InstallVoteRows();
    { // the main menu's intro: the game's init, or the port's Quit Game hook already there (called on)
        const uint32_t hook = uint32_t(reinterpret_cast<uintptr_t>(&IntroInit));
        const uint32_t now = *reinterpret_cast<const uint32_t*>(uintptr_t(kIntroVtable));
        MEMORY_BASIC_INFORMATION where = {};
        const bool ours = now != hook && VirtualQuery(reinterpret_cast<const void*>(uintptr_t(now)), &where, sizeof(where)) &&
            where.AllocationBase == GetModuleHandleW(L"core.dll");
        if (now == kIntroInit || ours) {
            g_PrevIntroInit = now;
            PatchBytes(kIntroVtable, &hook, 4);
        } else if (now != hook) {
            LOG_WARN("Online menu: the main menu's intro is not as expected; Online shows without it");
        }
    }
    std::memcpy(g_ValueVtable, reinterpret_cast<const void*>(uintptr_t(kOnOffVtable)), sizeof g_ValueVtable);
    g_OnOffDraw = reinterpret_cast<DrawFn>(uintptr_t(g_ValueVtable[3]));
    g_OnOffEvent = reinterpret_cast<ItemEventFn>(uintptr_t(g_ValueVtable[4]));
    g_ValueVtable[3] = uint32_t(reinterpret_cast<uintptr_t>(&ValueDraw));
    g_ValueVtable[4] = uint32_t(reinterpret_cast<uintptr_t>(&ValueEvent));
    g_RowBlur = reinterpret_cast<BlurFn>(uintptr_t(g_ValueVtable[kBlurSlot]));
    g_RowGlow = reinterpret_cast<GlowFn>(uintptr_t(g_ValueVtable[kGlowSlot])); // (the buttons' are the same two)
    g_ValueVtable[kBlurSlot] = uint32_t(reinterpret_cast<uintptr_t>(&RowBlur));
    g_ValueVtable[kGlowSlot] = uint32_t(reinterpret_cast<uintptr_t>(&RowGlow));
    g_ValueVtable[10] = uint32_t(reinterpret_cast<uintptr_t>(&MakeValueSlot));
    g_ValueVtable[27] = uint32_t(reinterpret_cast<uintptr_t>(&Nothing));
    if (g_ValueVtable[8] == kControlYes && g_ValueVtable[9] == kControlNo) {
        g_ValueVtable[8] = uint32_t(reinterpret_cast<uintptr_t>(&PopupYes));
        g_ValueVtable[9] = uint32_t(reinterpret_cast<uintptr_t>(&PopupNo));
    }
    g_ValueVtable[28] = uint32_t(reinterpret_cast<uintptr_t>(&Nothing));
    std::memcpy(g_ButtonVtable, reinterpret_cast<const void*>(uintptr_t(kButtonVtable)), sizeof g_ButtonVtable);
    g_ButtonEvent = reinterpret_cast<ItemEventFn>(uintptr_t(g_ButtonVtable[4]));
    g_ButtonVtable[4] = uint32_t(reinterpret_cast<uintptr_t>(&ButtonEvent));
    g_ButtonDraw = reinterpret_cast<DrawFn>(uintptr_t(g_ButtonVtable[3]));
    g_ButtonVtable[3] = uint32_t(reinterpret_cast<uintptr_t>(&ButtonDraw));
    g_ButtonVtable[kBlurSlot] = uint32_t(reinterpret_cast<uintptr_t>(&RowBlur));
    g_ButtonVtable[kGlowSlot] = uint32_t(reinterpret_cast<uintptr_t>(&RowGlow));
    g_ButtonVtable[10] = uint32_t(reinterpret_cast<uintptr_t>(&MakeButtonSlot));
    std::memcpy(g_KeyboardVtable, reinterpret_cast<const void*>(uintptr_t(kCodesKeyboardVtable)), sizeof g_KeyboardVtable);
    g_KeyboardVtable[kInitSlot] = uint32_t(reinterpret_cast<uintptr_t>(&KeyboardInit));
    g_KeyboardVtable[kDrawSlot] = uint32_t(reinterpret_cast<uintptr_t>(&KeyboardDraw));
    g_KeyboardVtable[kDoneSlot] = uint32_t(reinterpret_cast<uintptr_t>(&KeyboardDone));
    g_KeyboardVtable[kMakeSlot] = uint32_t(reinterpret_cast<uintptr_t>(&MakeKeyboardSlot));
    for (size_t i = 0; i < std::size(kKeyVtables); ++i) {
        const uint32_t hook = uint32_t(reinterpret_cast<uintptr_t>(kKeyHooks[i]));
        PatchBytes(kKeyVtables[i] + 4 * kEventSlot, &hook, 4);
    }
    { // the main menu's buttons: after the port's other hooks there, which are called on
        g_PrevSwitchEvent = *reinterpret_cast<const uint32_t*>(uintptr_t(kSwitchVtable + 4 * 4));
        g_PrevMainButtonEvent = *reinterpret_cast<const uint32_t*>(uintptr_t(kMainButtonVtable + 4 * 4));
        const uint32_t mainEvent = uint32_t(reinterpret_cast<uintptr_t>(&MainButtonEvent));
        PatchBytes(kMainButtonVtable + 4 * 4, &mainEvent, 4);
        g_PrevMainButtonDraw = *reinterpret_cast<const uint32_t*>(uintptr_t(kMainButtonVtable + 4 * 3));
        const uint32_t event = uint32_t(reinterpret_cast<uintptr_t>(&SwitchEvent));
        const uint32_t draw = uint32_t(reinterpret_cast<uintptr_t>(&MainButtonDraw));
        PatchBytes(kSwitchVtable + 4 * 4, &event, 4);
        PatchBytes(kMainButtonVtable + 4 * 3, &draw, 4);
    }

    SetMenuText(kRowText, Tw("Online"));
    SetMenuText("IDS_PORT_ONLINE_HOST", Tw("Host Game"));
    SetMenuText("IDS_PORT_ONLINE_JOIN", Tw("Join Game"));
    SetMenuText("IDS_PORT_ONLINE_SETTINGS", Tw("Online Settings"));
    SetMenuText("IDS_PORT_ONLINE_STATUS", L"Status");
    SetMenuText("IDS_PORT_ONLINE_NAME", Tw("Player Name"));
    SetMenuText("IDS_PORT_ROOM_TITLE", Tw("Room"));
    SetMenuText("IDS_PORT_ROOM_MODE", Tw("Match"));
    SetMenuText("IDS_PORT_ROOM_GAMEMODE", Tw("Game Mode"));
    SetMenuText("IDS_PORT_ROOM_CREATE", Tw("Create Room"));
    SetMenuText("IDS_PORT_LEGEND_REFRESH", Tw("Refresh"));
    SetMenuText("IDS_PORT_ROOM_ROUNDS", Tw("Rounds to Win"));
    SetMenuText("IDS_PORT_ROOM_ARENA", Tw("Arena"));
    SetMenuText("IDS_PORT_ROOM_REMATCH", Tw("Auto Rematch"));
    SetMenuText("IDS_PORT_ROOM_PUBLIC", Tw("Visibility"));
    SetMenuText("IDS_PORT_PUBLIC_TITLE", Tw("Public Rooms"));
    SetMenuText("IDS_PORT_PUB_STATUS", L"");
    SetMenuText("IDS_PORT_JOIN_TITLE", Tw("Join Room"));
    SetMenuText("IDS_PORT_JOIN_TEXT", L"");
    SetMenuText("IDS_PORT_ROOM_P1", L"");
    SetMenuText("IDS_PORT_ROOM_P2", L"");
    SetMenuText("IDS_PORT_ROOM_CODE", Tw("Room Code"));
    SetMenuText("IDS_PORT_ROOM_TIME", Tw("Time Limit"));
    SetMenuText("IDS_PORT_LEGEND_READY", Tw("Ready"));
    SetMenuText("IDS_PORT_ROOM_SETTINGS", Tw("Room Settings"));
    SetMenuText("IDS_PORT_ROOM_NAME", Tw("Room Name"));
    SetMenuText("IDS_PORT_JOINING_TITLE", Tw("Joining Room"));
    SetMenuText("IDS_PORT_GUEST_TITLE", Tw("Player Joining"));
    SetMenuText("IDS_PORT_LEAVE_TITLE", Tw("Leave Room"));
    SetMenuText("IDS_PORT_LEAVE_TEXT", L"");
    SetMenuText("IDS_PORT_LOST_TITLE", Tw("Connection Lost"));
    SetMenuText("IDS_PORT_LOST_TEXT", Tw("The connection to the other player was lost."));
    SetMenuText("IDS_PORT_ONLINE_PASTE", Tw("Paste"));
    SetMenuText("IDS_PORT_KEYBOARD_DONE", Tw("Done"));
    SetMenuText("IDS_PORT_NOTHING", L"");
    SetMenuTextRedirect(&RoundsTextRedirect);
    SetMenuText("IDS_PORT_ONLINE_PUBLIC", Tw("Public Rooms"));
    SetMenuText("IDS_PORT_NOTICE_TITLE", Tw("Online"));
    SetMenuText("IDS_PORT_NOTICE_TEXT", L"");
    SetMenuText("IDS_PORT_ONLINE_ENTER_CODE", Tw("Enter the Room Code"));
    g_PasteDown = false;
    g_OpenNotice = g_LeaveQuestion = g_FocusHidden = nullptr; // the last start's screens are gone, its popups with them
    g_HostForm = false;
    g_CoopAllUnlocked = false; // (a new start: the game's own code)
    for (int i = 0; i < kPictureCount; ++i) { // the last start's pictures are gone with it
        g_Pictures[i] = nullptr;
        g_PicturesTried[i] = false;
    }
    UpdateTexts();
    AddShellHandler("OnlineValue", &MakeValue);
    AddShellHandler("OnlineButton", &MakeButton);
    AddShellHandler("OnlineKeyboard", &MakeKeyboard);
    AddShellScreen(kSettingsFileName);
    AddShellScreen(kRoomFileName);
    AddShellScreen(kPublicFileName);
    AddShellScreen(kRoomSettingsFileName);
    net::StartLobby(); // a public room's announcements
    AddShellScreen(kCodeFile);
    RegisterResourceGenerator(&GenerateScreens);
}

} // namespace swrots::game
