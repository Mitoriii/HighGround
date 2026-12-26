// The game's in-game menus, extended (see menus.h).

#include "game/menus.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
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
    // The stubs live in the port's memory and survive reboots; the jumps are patched into every new image.
    static uint8_t* tableStub = Trampoline(kTableFind, sizeof(kTableFindBytes));
    static uint8_t* hudStub = Trampoline(kHudSetup, sizeof(kHudSetupBytes));
    g_OriginalTableFind = reinterpret_cast<TableFindFn>(tableStub);
    g_OriginalHudSetup = reinterpret_cast<HudSetupFn>(hudStub);
    PatchJump(kTableFind, reinterpret_cast<const void*>(&TableFindHook));
    PatchJump(kHudSetup, reinterpret_cast<const void*>(&HudSetupHook));
    if (matches(kShellSetup, kHudSetupBytes, sizeof(kHudSetupBytes))) {
        static uint8_t* shellStub = Trampoline(kShellSetup, sizeof(kHudSetupBytes));
        g_OriginalShellSetup = reinterpret_cast<HudSetupFn>(shellStub);
        PatchJump(kShellSetup, reinterpret_cast<const void*>(&ShellSetupHook));
    } else {
        LOG_WARN("Menus: the front end's setup is not as expected; no menu entries of the port's own in it");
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


} // namespace swrots::game
