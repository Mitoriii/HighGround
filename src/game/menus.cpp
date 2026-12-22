// The game's in-game menus, extended (see menus.h).

#include "game/menus.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <mutex>
#include <unordered_map>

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
volatile bool g_HudSetUp = false; // this boot
void __fastcall HudSetupHook(uint8_t* hud, void*)
{
    g_OriginalHudSetup(hud, nullptr);
    if (!g_HudSetUp)
        LOG_INFO("Menus: the in-game HUD is set up (a level)");
    g_HudSetUp = true;
}

// The shell, up while its +0xC has 0x40000.
static GAME_VA(kShell, 0x007F637C);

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
}

} // namespace swrots::game
