// The game's pause and time, and the player's profile across a restart (see session.h).

#include "game/session.h"

#include <windows.h>

#include <algorithm>
#include <cstring>

#include "d3d/d3d.h"
#include "game/characters.h"
#include "game/devmap.h"
#include "game/release.h"

namespace swrots::game {

namespace {

ULONGLONG g_RealTick = 0, g_GameTime = 100000;
int64_t g_MissionTime = -1;
uint32_t g_MissionStart = 0; // the game's start (d3d::DeviceGeneration) g_MissionTime counts from

// --- The profile across a restart --------------------------------------------------------------------------------
// A level change is a reboot; the game keeps the player's profile across one in `Z:\persist.tmp` (cache\persist.tmp):
// saved before it reboots (0x24D300, thiscall on the profile [0x7E8F24], which skips the write without a profile's
// data at +0x3C) and read by the next start only when its arguments say v_sessionCreated:1, which also lands the
// menus on the main menu (0x2FAFA0) instead of the title. A duel the port starts brings them
// along, with the controller and memory unit in use (the session settings [[0x66F7A4] +4]: +0x84, +0x80), and goes
// back to the main menu the same way.
static GAME_VA(kProfile, 0x007E8F24);
static GAME_VA(kSaveProfile, 0x0024D300);
static GAME_VA(kSessionSettings, 0x0066F7A4);

// Saves the profile for the next start; false without one (a start from Default_Xbox.cfg, before the menus).
bool SaveProfile(int& controller, int& memoryUnit)
{
    __try {
        uint8_t* profile = *reinterpret_cast<uint8_t**>(uintptr_t(kProfile));
        if (!profile || !*reinterpret_cast<void**>(profile + 0x3C))
            return false;
        if (!reinterpret_cast<bool(__fastcall*)(uint8_t*, void*)>(uintptr_t(kSaveProfile))(profile, nullptr))
            return false;
        uint8_t* settings = *reinterpret_cast<uint8_t**>(*reinterpret_cast<uintptr_t*>(uintptr_t(kSessionSettings)) + 4);
        controller = settings ? *reinterpret_cast<int*>(settings + 0x84) : 0;
        memoryUnit = settings ? *reinterpret_cast<int*>(settings + 0x80) : 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace

// The game's pause: the time manager (TManager_Time, [[0x68D944] +0x5C]) has a frozen state on its stack (+0x14 set,
// +0x38 its entries: only the pause pushes one, 0xA7A30; see fixes.cpp).
bool GamePaused()
{
    __try {
        uint8_t* services = *reinterpret_cast<uint8_t**>(uintptr_t(Va(0x0068D944)));
        uint8_t* time = services ? *reinterpret_cast<uint8_t**>(services + 0x5C) : nullptr;
        return time && time[0x14] && *reinterpret_cast<uint32_t*>(time + 0x38) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void GameTimeFrame()
{
    const ULONGLONG now = GetTickCount64();
    if (g_RealTick && !GamePaused())
        g_GameTime += std::min<ULONGLONG>(now - g_RealTick, 250); // a long frame (a load) counts as a short one
    if (!PlayerInLevel() || LevelPlayerClass().empty() || BootIsVersusDuel()) {
        g_MissionTime = -1;
    } else if (g_MissionTime < 0 || g_MissionStart != d3d::DeviceGeneration()) {
        g_MissionTime = 0;
        g_MissionStart = d3d::DeviceGeneration();
    } else if (!GamePaused()) {
        g_MissionTime += int64_t(now - g_RealTick);
    }
    g_RealTick = now;
}

int64_t MissionTime() { return g_MissionTime; }

uint64_t GameTime()
{
    return g_GameTime;
}

bool SaveProfileForStart(int& controller, int& memoryUnit) { return SaveProfile(controller, memoryUnit); }

// (apart: __try does not go with objects to destroy)
static bool ReadProfileName(wchar_t (&name)[11])
{
    __try {
        const uint8_t* source = *reinterpret_cast<uint8_t**>(uintptr_t(kProfile));
        const uint8_t* profile = source ? *reinterpret_cast<uint8_t* const*>(source + 0x3C) : nullptr;
        if (!profile)
            return false;
        std::memcpy(name, profile + 0xC, 20); // (as in its file, from +4)
        name[10] = 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::wstring LoadedProfileName()
{
    wchar_t name[11] = {};
    return ReadProfileName(name) ? std::wstring(name) : std::wstring();
}

std::string ProfileSessionArguments()
{
    int controller = 0, memoryUnit = 0;
    if (!SaveProfile(controller, memoryUnit))
        return {};
    return " v_sessionCreated:1 playlicensemovie:0 title:0 controller:" + std::to_string(controller) +
        " memoryunit:" + std::to_string(memoryUnit);
}

} // namespace swrots::game
