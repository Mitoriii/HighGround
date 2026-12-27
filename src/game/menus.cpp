// The game's in-game menus, extended (see menus.h).

#include "game/menus.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/log.h"
#include "core/patch.h"
#include "game/release.h"
#include "game/resources.h"

namespace swrots::game {

namespace {

// The game's string hash (cdecl (const char*) -> key): item, screen and text id names are keyed by it.
static GAME_VA(kStringHash, 0x00222BA0);

// --- Texts ---
// The menus look a text id up in the language's string table (0x23B6E0, thiscall (TString* out, const key*),
// a binary search; `out` gets the text, or null when the table has no such id). A text is wide characters,
// its length first. An id of the
// port's own gets the port's text (a buffer kept for the session, so a menu item keeps showing what is
// written into it later).
static GAME_VA(kTableFind, 0x0023B6E0);
constexpr uint8_t kTableFindBytes[] = { 0x53, 0x8B, 0x5C, 0x24, 0x0C }; // push ebx; mov ebx, [esp + 0xC]
constexpr size_t kTextCapacity = 96;
using TableFindFn = void*(__fastcall*)(uint8_t*, void*, uint32_t*, const uint32_t*);
TableFindFn g_OriginalTableFind = nullptr;
std::mutex g_TextLock;
std::unordered_map<uint32_t, std::unique_ptr<wchar_t[]>> g_Texts;

std::vector<uint32_t (*)(uint32_t)> g_TextRedirects;

void* __fastcall TableFindHook(uint8_t* table, void*, uint32_t* out, const uint32_t* key)
{
    uint32_t redirected = 0;
    for (auto redirect : g_TextRedirects) {
        if (!key)
            break;
        redirected = redirect(*key);
        if (redirected != *key) {
            void* result = g_OriginalTableFind(table, nullptr, out, &redirected);
            if (out && *out)
                return result;
            std::lock_guard<std::mutex> lock(g_TextLock); // or one of the port's own texts
            auto it = g_Texts.find(redirected);
            if (out && it != g_Texts.end()) {
                *out = uint32_t(reinterpret_cast<uintptr_t>(it->second.get()));
                return result;
            }
        }
    }
    void* result = g_OriginalTableFind(table, nullptr, out, key);
    if (out && !*out && key) {
        std::lock_guard<std::mutex> lock(g_TextLock);
        auto it = g_Texts.find(*key);
        if (it != g_Texts.end())
            *out = uint32_t(reinterpret_cast<uintptr_t>(it->second.get()));
    }
    return result;
}

// --- In a level ---
// The in-game HUD's setup (IVaderHUD 0x2A8600): once a level's boot.
static GAME_VA(kHudSetup, 0x002A8600);
constexpr uint8_t kHudSetupBytes[] = { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x83, 0xEC, 0x0C };
using HudSetupFn = void(__fastcall*)(uint8_t*, void*);
HudSetupFn g_OriginalHudSetup = nullptr;
void AddHudHandlers(uint8_t* hud);
volatile bool g_HudSetUp = false; // this boot
void __fastcall HudSetupHook(uint8_t* hud, void*)
{
    g_OriginalHudSetup(hud, nullptr);
    if (!g_HudSetUp)
        LOG_INFO("Menus: the in-game HUD is set up (a level)");
    g_HudSetUp = true;
    AddHudHandlers(hud);
}

// The shell, up while its +0xC has 0x40000.
static GAME_VA(kShell, 0x007F637C);

// --- The front end's actions ---
// The shell registers its menus' actions by name as it sets up (VaderShell 0x2FA610, the HUD setup's prologue):
// {name, prototype} pairs appended to its list at +0x268 (0x157300, thiscall (const {name, prototype}*)). An
// item's action string picks the prototype, whose vtable slot 10 makes the item's own handler.
static GAME_VA(kShellSetup, 0x002FA610);
static GAME_VA(kAddHandler, 0x00157300);
constexpr uint32_t kShellHandlers = 0x268;
HudSetupFn g_OriginalShellSetup = nullptr;
struct Handler {
    std::string name;
    MenuHandlerMaker make;
};
std::vector<Handler> g_ShellHandlers;

void __fastcall ShellSetupHook(uint8_t* shell, void*)
{
    g_OriginalShellSetup(shell, nullptr);
    for (const Handler& handler : g_ShellHandlers) {
        struct {
            const char* name;
            uint8_t* prototype;
        } entry = { handler.name.c_str(), handler.make() };
        if (entry.prototype)
            reinterpret_cast<void(__fastcall*)(uint8_t*, void*, const void*)>(uintptr_t(kAddHandler))(
                shell + kShellHandlers, nullptr, &entry);
    }
}

// The On/Off control's two texts: the ids it pushes (at 0x2D8EAB, 0x2D8EFF) are read from the port's buffers.
static GAME_VA(kOnTextPush, 0x002D8EAB);
static GAME_VA(kOffTextPush, 0x002D8EFF);
static GAME_VA(kOnText, 0x005D6F08);
static GAME_VA(kOffText, 0x005D6EF8);
char g_OnText[64] = "IDS_SHELL_ON", g_OffText[64] = "IDS_SHELL_OFF";

// --- The front end's screens ---
// gameinfo\shelllist.txt (in the shared PAK) lists the front end's screens, one compiled file a line
// (VaderShell 0x2F9530 makes a screen of each).
constexpr char kShellList[] = "gameinfo\\shelllist.txt";
std::vector<std::string> g_ShellScreens;

void PatchShellList(std::vector<uint8_t>& data)
{
    std::string text(data.begin(), data.end());
    for (const std::string& screen : g_ShellScreens) {
        constexpr int kMenuType = 31;
        if (!DeclareGeneratedResource(screen, kMenuType))
            LOG_WARN("Menus: %s could not be declared", screen.c_str());
        if (text.find(screen) != std::string::npos)
            continue;
        if (!text.empty() && text.back() != '\n')
            text += "\r\n";
        text += screen + "\r\n";
    }
    data.assign(text.begin(), text.end());
}

// A change of the shell's screen: its transition object ([shell] +0xDD0) latches the screen's name (0x2D1B80, thiscall
// (const TString*); the name from text by 0x222FA0, cdecl (TString* out, const char*)), as the fighters' select goes
// to the arena's (0x2D4D85).
constexpr uint32_t kShellTransition = 0xDD0;
static GAME_VA(kTransitionTo, 0x002D1B80);
static GAME_VA(kTextToString, 0x00222FA0);

// The HUD registers its menus' actions the same way, in the same place (IVaderHUD 0x2A8600: its list at +0x268).
std::vector<Handler> g_HudHandlers;

void AddHudHandlers(uint8_t* hud)
{
    for (const Handler& handler : g_HudHandlers) {
        struct {
            const char* name;
            uint8_t* prototype;
        } entry = { handler.name.c_str(), handler.make() };
        if (entry.prototype)
            reinterpret_cast<void(__fastcall*)(uint8_t*, void*, const void*)>(uintptr_t(kAddHandler))(
                hud + kShellHandlers, nullptr, &entry);
    }
}

uint8_t* Trampoline(uint32_t address, uint32_t length)
{
    uint8_t* stub = AllocStub(length + 5);
    std::memcpy(stub, reinterpret_cast<const void*>(uintptr_t(address)), length); // the running release's own bytes
    stub[length] = 0xE9;
    const int32_t rel = int32_t(address + length) - int32_t(uintptr_t(stub) + length + 5);
    std::memcpy(stub + length + 1, &rel, 4);
    return stub;
}

} // namespace

uint32_t MenuKey(const char* name)
{
    return reinterpret_cast<uint32_t(__cdecl*)(const char*)>(uintptr_t(kStringHash))(name);
}

void SetMenuText(const char* id, const std::wstring& text)
{
    const uint32_t key = MenuKey(id);
    std::lock_guard<std::mutex> lock(g_TextLock);
    std::unique_ptr<wchar_t[]>& buffer = g_Texts[key];
    if (!buffer) {
        buffer.reset(new wchar_t[kTextCapacity]());
        buffer[0] = 0;
    }
    // As the string table has them: the length first, then the characters.
    const size_t length = std::min(text.size(), kTextCapacity - 2);
    buffer[0] = wchar_t(length);
    std::memcpy(buffer.get() + 1, text.data(), length * sizeof(wchar_t));
    // (and nothing after it: the rest of the buffer cleared, so no reader can come across an older text's or the
    // heap's leftovers past its end; seen once on an objective, a path's piece after it)
    std::fill(buffer.get() + length + 1, buffer.get() + kTextCapacity, wchar_t(0));
}

void SetMenuTextRedirect(uint32_t (*redirect)(uint32_t key))
{
    if (std::find(g_TextRedirects.begin(), g_TextRedirects.end(), redirect) == g_TextRedirects.end())
        g_TextRedirects.push_back(redirect);
}

const wchar_t* MenuTextBuffer(const char* id)
{
    std::lock_guard<std::mutex> lock(g_TextLock);
    auto it = g_Texts.find(MenuKey(id));
    return it == g_Texts.end() ? nullptr : it->second.get();
}

void AddShellHandler(const char* name, MenuHandlerMaker make)
{
    for (const Handler& handler : g_ShellHandlers)
        if (handler.name == name)
            return;
    g_ShellHandlers.push_back({ name, make });
}

void AddHudHandler(const char* name, MenuHandlerMaker make)
{
    for (const Handler& handler : g_HudHandlers)
        if (handler.name == name)
            return;
    g_HudHandlers.push_back({ name, make });
}

bool InShell()
{
    __try {
        uint8_t* shell = *reinterpret_cast<uint8_t**>(uintptr_t(kShell));
        return shell && (*reinterpret_cast<uint32_t*>(shell + 0xC) & 0x40000) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool InLevel()
{
    return g_HudSetUp;
}

void AddShellScreen(const std::string& lowerXmlName)
{
    if (std::find(g_ShellScreens.begin(), g_ShellScreens.end(), lowerXmlName) == g_ShellScreens.end())
        g_ShellScreens.push_back(lowerXmlName);
}

bool GoToShellScreen(const char* name)
{
    __try {
        uint8_t* shell = *reinterpret_cast<uint8_t**>(uintptr_t(kShell));
        uint8_t* transition = shell ? *reinterpret_cast<uint8_t**>(shell + kShellTransition) : nullptr;
        if (!transition)
            return false;
        uint32_t text = 0; // a TString
        reinterpret_cast<void*(__cdecl*)(uint32_t*, const char*)>(uintptr_t(kTextToString))(&text, name);
        reinterpret_cast<void(__fastcall*)(uint8_t*, void*, const uint32_t*)>(uintptr_t(kTransitionTo))(transition,
            nullptr, &text);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void SetOnOffTexts(const char* on, const char* off)
{
    strcpy_s(g_OnText, on ? on : "IDS_SHELL_ON");
    strcpy_s(g_OffText, off ? off : "IDS_SHELL_OFF");
}

void InstallMenus()
{
    const auto matches = [](uint32_t address, const uint8_t* bytes, size_t length) {
        return MatchesCode(address, bytes, length);
    };
    if (!matches(kTableFind, kTableFindBytes, sizeof(kTableFindBytes)) ||
        !matches(kHudSetup, kHudSetupBytes, sizeof(kHudSetupBytes))) {
        LOG_WARN("Menus: the menu code is not as expected; no texts of the port's own in them");
        return;
    }
    g_HudSetUp = false; // a new image: the front end or a level, to be seen
    // The stubs are made again at every start (ResetStubsForBoot), as the jumps into every new image.
    uint8_t* tableStub = Trampoline(kTableFind, sizeof(kTableFindBytes));
    uint8_t* hudStub = Trampoline(kHudSetup, sizeof(kHudSetupBytes));
    g_OriginalTableFind = reinterpret_cast<TableFindFn>(tableStub);
    g_OriginalHudSetup = reinterpret_cast<HudSetupFn>(hudStub);
    PatchHook(kTableFind, reinterpret_cast<const void*>(&TableFindHook));
    PatchHook(kHudSetup, reinterpret_cast<const void*>(&HudSetupHook));
    if (matches(kShellSetup, kHudSetupBytes, sizeof(kHudSetupBytes))) {
        uint8_t* shellStub = Trampoline(kShellSetup, sizeof(kHudSetupBytes));
        g_OriginalShellSetup = reinterpret_cast<HudSetupFn>(shellStub);
        PatchHook(kShellSetup, reinterpret_cast<const void*>(&ShellSetupHook));
        RegisterResourcePatch(kShellList, &PatchShellList);
    } else {
        LOG_WARN("Menus: the front end's setup is not as expected; no menu entries of the port's own in it");
    }
    const auto pushes = [&](uint32_t at, uint32_t text) {
        return *reinterpret_cast<const uint8_t*>(uintptr_t(at)) == 0x68 &&
            *reinterpret_cast<const uint32_t*>(uintptr_t(at + 1)) == text;
    };
    if (pushes(kOnTextPush, kOnText) && pushes(kOffTextPush, kOffText)) {
        SetOnOffTexts(nullptr, nullptr);
        const uint32_t on = uint32_t(reinterpret_cast<uintptr_t>(g_OnText));
        const uint32_t off = uint32_t(reinterpret_cast<uintptr_t>(g_OffText));
        PatchBytes(kOnTextPush + 1, &on, 4);
        PatchBytes(kOffTextPush + 1, &off, 4);
    }
}

std::vector<uint8_t> MenuString(const std::string& text)
{
    std::vector<uint8_t> out(4 + text.size());
    const uint32_t length = uint32_t(text.size());
    std::memcpy(out.data(), &length, 4);
    std::memcpy(out.data() + 4, text.data(), text.size());
    return out;
}

size_t MenuFind(const std::vector<uint8_t>& data, const std::vector<uint8_t>& what, size_t from, size_t to)
{
    to = std::min(to, data.size());
    for (size_t i = from; i + what.size() <= to; ++i)
        if (std::memcmp(data.data() + i, what.data(), what.size()) == 0)
            return i;
    return std::string::npos;
}

bool MenuReplaceString(std::vector<uint8_t>& data, size_t begin, size_t& end, const std::string& from, const std::string& to)
{
    const std::vector<uint8_t> a = MenuString(from), b = MenuString(to);
    const size_t at = MenuFind(data, a, begin, end);
    if (at == std::string::npos)
        return false;
    data.erase(data.begin() + at, data.begin() + at + a.size());
    data.insert(data.begin() + at, b.begin(), b.end());
    end = end - a.size() + b.size();
    return true;
}

bool MenuRowBlock(const std::vector<uint8_t>& data, const std::string& name, size_t& begin, size_t& end)
{
    const std::vector<uint8_t> item = MenuString("screenItem");
    std::vector<uint8_t> what = item;
    const std::vector<uint8_t> n = MenuString(name);
    what.insert(what.end(), n.begin(), n.end());
    begin = MenuFind(data, what, 0, data.size());
    if (begin == std::string::npos)
        return false;
    const size_t child = MenuFind(data, item, begin + 1, data.size());
    end = child == std::string::npos ? std::string::npos : MenuFind(data, item, child + 1, data.size());
    return end != std::string::npos;
}

bool MenuItemBlock(const std::vector<uint8_t>& data, const std::string& name, size_t& begin, size_t& end)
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

bool MenuAddItems(std::vector<uint8_t>& data, uint32_t more)
{
    // After a u32 of the file's own: the screen's name and its first item's name, then the count.
    uint32_t nameLength, firstLength;
    if (data.size() < 12)
        return false;
    std::memcpy(&nameLength, data.data() + 4, 4);
    if (nameLength > 64 || data.size() < 12 + size_t(nameLength))
        return false;
    std::memcpy(&firstLength, data.data() + 8 + nameLength, 4);
    const size_t at = 12 + size_t(nameLength) + firstLength;
    if (firstLength > 64 || data.size() < at + 4)
        return false;
    uint32_t count;
    std::memcpy(&count, data.data() + at, 4);
    count += more;
    std::memcpy(data.data() + at, &count, 4);
    return true;
}

bool MenuItemPosition(std::vector<uint8_t>& block, float* x, float* y, bool write)
{
    // "screenItem", the name, a u32, then x and y.
    const size_t nameAt = MenuString("screenItem").size();
    if (block.size() < nameAt + 4)
        return false;
    uint32_t nameLength;
    std::memcpy(&nameLength, block.data() + nameAt, 4);
    const size_t at = nameAt + 4 + nameLength + 4;
    if (block.size() < at + 8)
        return false;
    if (write) {
        std::memcpy(block.data() + at, x, 4);
        std::memcpy(block.data() + at + 4, y, 4);
    } else {
        std::memcpy(x, block.data() + at, 4);
        std::memcpy(y, block.data() + at + 4, 4);
    }
    return true;
}


namespace {

constexpr const char* kSettingsFile = "interfc\\front_end\\xml\\settings.xml";
constexpr const char* kSettingsRows[] = { "controller", "vibration", "subtitles", "musicvolume", "effectsvolume",
    "dialoguevolume", "difficulty", "codes", "restoredefaults" };
constexpr const char* kSettingsVeils[] = { "controllerveil", "vibrationveil", "subtitlesveil", "mvolumeveil",
    "evolumeveil", "dvolumeveil", "difficultyveil", "codesveil", "restoreveil" };
constexpr float kSettingsStep = 24.0f;

// A top-level item without children (a veil): where it starts and where the next item starts.
bool ItemBlock(const std::vector<uint8_t>& data, const std::string& name, size_t& begin, size_t& end)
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

// A row from a template row: its name, text, neighbours and action (the template's in the order they come: its name,
// text id, down, up, [the Codes row's screen,] action).
bool MakeRow(std::vector<uint8_t>& row, const std::string& templateName, const std::string& textId,
    const std::string& down, const std::string& up, const std::string& action, const ShellScreenRow& r, const std::string& rowDown,
    const std::string& rowUp, const std::string& newAction)
{
    const size_t nameAt = MenuString("screenItem").size();
    size_t end = row.size();
    bool ok = MenuReplaceString(row, 0, end, templateName, r.name) &&
              MenuReplaceString(row, nameAt + 4, end, textId, r.textId) &&
              MenuReplaceString(row, nameAt + 4, end, down, rowDown) &&
              MenuReplaceString(row, nameAt + 4, end, up, rowUp);
    if (ok && r.button) // the Codes row's screen: none of the port's rows goes to it
        ok = MenuReplaceString(row, nameAt + 4, end, templateName, r.name);
    return ok && MenuReplaceString(row, nameAt + 4, end, action, newAction);
}

} // namespace

bool BuildSettingsScreen(std::vector<uint8_t>& data, const char* screenName, const std::vector<ShellScreenRow>& rows,
    const char* titleId, const char* valueAction, const char* buttonAction, const char* focus)
{
    const std::string first = focus ? focus : rows[0].name;
    if (!ReadDiscResource(kSettingsFile, data))
        return false;
    size_t valueBegin, valueEnd, buttonBegin, buttonEnd, veilBegin, veilEnd;
    if (!MenuRowBlock(data, "subtitles", valueBegin, valueEnd) || !MenuRowBlock(data, "codes", buttonBegin, buttonEnd) ||
        !ItemBlock(data, "restoreveil", veilBegin, veilEnd)) {
        LOG_WARN("Menus: the Settings screen is not as expected; no %s screen", screenName);
        return false;
    }
    const std::vector<uint8_t> valueRow(data.begin() + valueBegin, data.begin() + valueEnd);
    const std::vector<uint8_t> buttonRow(data.begin() + buttonBegin, data.begin() + buttonEnd);
    const std::vector<uint8_t> veil(data.begin() + veilBegin, data.begin() + veilEnd);
    const int count = int(rows.size()), settingsRows = int(std::size(kSettingsRows));
    int itemDelta = 0;
    // more rows than Settings has: copies after its last row, and a veil each after its last veil (their places set
    // below with the others)
    for (int i = settingsRows; i < count; ++i) {
        size_t begin, end;
        if (!MenuRowBlock(data, kSettingsRows[settingsRows - 1], begin, end))
            return false;
        data.insert(data.begin() + end, buttonRow.begin(), buttonRow.end());
        if (!ItemBlock(data, kSettingsVeils[settingsRows - 1], begin, end))
            return false;
        std::vector<uint8_t> v = veil;
        float x, y;
        MenuItemPosition(v, &x, &y, false);
        y += kSettingsStep * float(i - settingsRows + 1);
        MenuItemPosition(v, &x, &y, true);
        size_t vEnd = v.size();
        MenuReplaceString(v, 0, vEnd, kSettingsVeils[settingsRows - 1], "portveil" + std::to_string(i));
        data.insert(data.begin() + end, v.begin(), v.end());
        itemDelta += 2;
    }
    // the rows, from the last back (a change moves only what follows it): the first nine replace Settings' rows in
    // place, the extra copies are replaced from the end
    std::vector<std::pair<size_t, size_t>> blocks;
    {
        size_t at = 0;
        for (int i = 0; i < std::max(count, settingsRows); ++i) {
            size_t begin, end;
            const std::string name = i < settingsRows ? kSettingsRows[i] : "codes";
            if (i < settingsRows) {
                if (!MenuRowBlock(data, name, begin, end))
                    return false;
            } else { // the copies: the next "codes" row after the last
                const std::vector<uint8_t> item = MenuString("screenItem");
                std::vector<uint8_t> what = item;
                const std::vector<uint8_t> n = MenuString("codes");
                what.insert(what.end(), n.begin(), n.end());
                begin = MenuFind(data, what, at, data.size());
                if (begin == std::string::npos)
                    return false;
                const size_t child = MenuFind(data, item, begin + 1, data.size());
                end = child == std::string::npos ? std::string::npos : MenuFind(data, item, child + 1, data.size());
                if (end == std::string::npos)
                    return false;
            }
            at = end;
            blocks.push_back({ begin, end });
        }
    }
    float x = 106.0f, firstY = 138.0f;
    for (int i = int(blocks.size()) - 1; i >= 0; --i) {
        const size_t begin = blocks[size_t(i)].first, end = blocks[size_t(i)].second;
        if (i >= count) { // a Settings row the screen does not need (its veil goes after: the veils come first)
            data.erase(data.begin() + begin, data.begin() + end);
            itemDelta -= 1;
            continue;
        }
        const ShellScreenRow& r = rows[size_t(i)];
        std::vector<uint8_t> row = r.button ? buttonRow : valueRow;
        const std::string down = rows[size_t((i + 1) % count)].name, up = rows[size_t((i + count - 1) % count)].name;
        const bool ok = r.button ? MakeRow(row, "codes", "IDS_SHELL_CODES", "restoredefaults", "difficulty",
                                       "SettingsScreenButton", r, down, up, buttonAction)
                                 : MakeRow(row, "subtitles", "IDS_SHELL_SUBTITLES", "musicvolume", "vibration",
                                       "SettingsScreenOnOffControl", r, down, up, valueAction);
        if (!ok) {
            LOG_WARN("Menus: the Settings screen's rows are not as expected; no %s screen", screenName);
            return false;
        }
        float y = firstY + kSettingsStep * float(i);
        MenuItemPosition(row, &x, &y, true);
        data.erase(data.begin() + begin, data.begin() + end);
        data.insert(data.begin() + begin, row.begin(), row.end());
    }
    for (int i = count; i < settingsRows; ++i) {
        size_t vb, ve;
        if (ItemBlock(data, kSettingsVeils[i], vb, ve)) {
            data.erase(data.begin() + vb, data.begin() + ve);
            itemDelta -= 1;
        }
    }
    // the screen's name and its first item, then its number of items (after them), then the title
    size_t end = 64;
    if (!MenuReplaceString(data, 0, end, "settings", screenName) ||
        !MenuReplaceString(data, 0, end, "controller", first)) {
        LOG_WARN("Menus: the Settings screen's header is not as expected; no %s screen", screenName);
        return false;
    }
    const size_t countAt = 4 + MenuString(screenName).size() + MenuString(first).size();
    uint32_t items;
    std::memcpy(&items, data.data() + countAt, 4);
    items = uint32_t(int(items) + itemDelta);
    std::memcpy(data.data() + countAt, &items, 4);
    end = data.size();
    if (!MenuReplaceString(data, 0, end, "IDS_SETTINGS", titleId))
        LOG_WARN("Menus: the Settings screen's title is not as expected");
    return true;
}


} // namespace swrots::game
