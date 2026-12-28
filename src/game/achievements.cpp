// Recomp Achievements for RecompLauncher (see achievements.h, docs/achievements.md).
//
// The port fires named events through the rl_achievements library (third_party/rl_achievements); the list kept by
// RecompLauncher maps each to an achievement. What the game itself records is read where it records it:
//
//  - A story mission's end: the mission end screen's handler (ShellMissionEndHandlers.cpp) gives the mission's
//    unlocks in 0x2CEE00 (thiscall, no arguments), called when the screen opens on the last mission (0x2CFD7A)
//    and when the player leaves it (0x2D008F).
//  - A bonus mission cleared: the shell's start (0x2FAFA0, the front end's vtable slot at 0x5DB164) shows
//    IDS_SHELL_BONUS_MISSION_CLEARED when this start's launch settings ([0x7F33FC] +0x8D, v_bonusMissionMode) say
//    so. The game keeps no record of it, so the port does (saves\achievements.ini).
//  - The profile ([0x7E8F24] +0x3C, 0x33C bytes): the duelists' locks +0x2A8 (9 bytes; slots 0 and 1 are always
//    open), the arenas' +0x2BA (14 bytes), the concept art +0x2C8 (57 pairs of bytes: either byte set shows the
//    picture), and the experience spent on each skill: 5 combat skills from +0x60 and 7 Force powers from +0x74
//    for Anakin, +0x98 and +0xAC for Obi-Wan (a skill's level is 1 + value / 20000, and 3 is the highest).
//    A saved game loaded from the menus (0x24C6F0 called at 0x24D611) replaces the profile: what it already has
//    is told as had before, not as earned now.
//  - A duel: the round's state ([0x7EB964] +0x240); its winner is the fighter still standing when the round ends.
//    The match's: the launch settings' rounds won (+0x84 player 1, +0x88 player 2) over half its rounds (+0x7C), the
//    game's own test for its end (0x2DFE80 in the PAL executable).
//  - A two-player mission completed: as a bonus mission, with the launch settings' +0x8E (v_challengeMissionMode). The
//    game starts its menus with it at 1 only once the mission is completed (0 when it is lost or quit). Online the
//    guest starts the menus with the host's own launch, so both PCs have it.

#include "game/achievements.h"

#include <windows.h>

#include <cctype>
#include <cstring>
#include <string>

#include "core/log.h"
#include "core/patch.h"
#include "game/characters.h"
#include "game/release.h"
#include "game/versus.h"
#include "kernel/kernel.h"
#include "kernel/sched.h"
#include "net/session.h"
#include "version.h"

extern "C" {
#include "rl_achievements.h"
}

namespace swrots::game {

namespace {

static GAME_VA(kProfileSource, 0x007E8F24);
static GAME_VA(kLaunchSettings, 0x007F33FC);
static GAME_VA(kMissionUnlocks, 0x002CEE00);
static GAME_VA(kMissionUnlocksCallLast, 0x002CFD7A);
static GAME_VA(kMissionUnlocksCallLeave, 0x002D008F);
static GAME_VA(kShellStart, 0x002FAFA0);
static GAME_VA(kShellStartSlot, 0x005DB164);
static GAME_VA(kLoadProfile, 0x0024C6F0);
static GAME_VA(kLoadProfileCall, 0x0024D611);
static GAME_VA(kVersusGame, 0x007EB964);
static GAME_VA(kVersusFighter, 0x0027AB30);

constexpr const char* kStoryMissions[] = { "m01_sep_hangar_01", "m02a_sep_generators", "m02b_sep_elevator",
    "m03_sep_throneroom", "m04_sep_corridors", "m05_sep_bridge", "m06a_uta_separatisthq", "m06b_uta_controlroom",
    "m07_uta_grievous", "m08_cor_palpatinesoffice", "m09a_cor_temple", "m10_cor_jeditrainingarena",
    "m11a_uta_order66", "m12b_mus_assassin", "m13_cor_templeaftermath", "m14_mus_theduelobi",
    "m15_mus_theduelanakin" };
// The single-player bonus missions and their events.
constexpr struct {
    const char* map;
    const char* event;
} kBonusMissions[] = { { "u106_uta_gbg", "bonus_bodyguards" }, { "u107_uta_grievoussurvival", "bonus_grievous" },
    { "u112_mus_lava", "bonus_lava" }, { "u113_cor_yoda", "bonus_yoda" }, { "u170_ep4_deathstar_01", "bonus_deathstar" } };
constexpr int kBonusCount = int(sizeof(kBonusMissions) / sizeof(kBonusMissions[0]));
// The two-player bonus missions.
constexpr const char* kCoopMissions[] = { "u102_sep_cargo_hold", "u105_sep_escort", "u106_uta_survival",
    "u109_cor_jedisurvival" };

bool g_Started = false;      // the library, once for the process
std::wstring g_IniFile;      // saves\achievements.ini
std::string g_LastMap;       // the last level started that is not the shell (lower case)
bool g_CoopMap = false;       // this start runs one of the two-player bonus missions
bool g_ChallengeMode = false; // and it was started from the menus, for two players
bool g_CoopTold = false, g_DuelTold = false;
bool g_CoopOnline = false;    // the last two-player mission played was played online (kept until the menus are back)
bool g_MatchOpen = false;     // this start's duel was seen without a winner yet
int g_RoundState = -1;

// What the profile shows, for telling a change from what was there.
enum Fact { ObiwanSkills, AnakinSkills, AllDuelists, AllArenas, AllConceptArt, FactCount };
constexpr const char* kFactEvents[FactCount] = { "skills_obiwan", "skills_anakin", "all_duelists", "all_arenas",
    "all_concept_art" };
bool g_Facts[FactCount] = {};
bool g_HaveFacts = false; // g_Facts is the profile's as last seen

void Event(const char* name, bool earlier = false)
{
    LOG_INFO("Achievements: %s%s", name, earlier ? " (had before)" : "");
    if (earlier)
        rl_ach_event_earlier(name);
    else
        rl_ach_event(name);
}

std::string Lower(std::string text)
{
    for (char& c : text)
        c = char(tolower(static_cast<unsigned char>(c)));
    return text;
}

// A launch argument's value ("map:" -> the map), lower case; empty without it.
std::string Argument(const std::string& arguments, const char* name)
{
    const std::string words = " " + Lower(arguments) + " ";
    const std::string key = std::string(" ") + name;
    const size_t at = words.find(key);
    if (at == std::string::npos)
        return {};
    const size_t from = at + key.size();
    return words.substr(from, words.find(' ', from) - from);
}

// --- The bonus missions cleared (the port's own record) ----------------------------------------------------------

bool BonusCleared(int index)
{
    return GetPrivateProfileIntW(L"BonusMissions", std::wstring(kBonusMissions[index].map,
        kBonusMissions[index].map + strlen(kBonusMissions[index].map)).c_str(), 0, g_IniFile.c_str()) != 0;
}

void SetBonusCleared(int index)
{
    WritePrivateProfileStringW(L"BonusMissions", std::wstring(kBonusMissions[index].map,
        kBonusMissions[index].map + strlen(kBonusMissions[index].map)).c_str(), L"1", g_IniFile.c_str());
}

// --- Story missions ----------------------------------------------------------------------------------------------

void MissionEnded()
{
    for (const char* mission : kStoryMissions)
        if (g_LastMap == mission) {
            // "mission_m02a" from "m02a_sep_generators"
            Event(("mission_" + g_LastMap.substr(0, g_LastMap.find('_'))).c_str());
            return;
        }
    LOG_INFO("Achievements: a mission ended, but the last level started (%s) is not a story mission",
        g_LastMap.empty() ? "none" : g_LastMap.c_str());
}

void __fastcall MissionUnlocksHook(uint8_t* screen, void*)
{
    reinterpret_cast<void(__fastcall*)(uint8_t*, void*)>(uintptr_t(kMissionUnlocks))(screen, nullptr);
    MissionEnded();
}

// --- Bonus missions ----------------------------------------------------------------------------------------------

void ShellStarted()
{
    bool cleared = false, coopCleared = false;
    __try {
        const uint8_t* settings = *reinterpret_cast<const uint8_t* const*>(uintptr_t(kLaunchSettings));
        cleared = settings && settings[0x8D] == 1;
        coopCleared = settings && settings[0x8E] == 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    if (coopCleared) {
        LOG_INFO("Achievements: a two-player mission was completed%s", g_CoopOnline ? " online" : "");
        if (g_CoopOnline)
            Event("online_coop_cleared");
    }
    g_CoopOnline = false; // told once for this mission
    if (!cleared)
        return;
    for (int i = 0; i < kBonusCount; ++i) {
        if (g_LastMap != kBonusMissions[i].map)
            continue;
        Event(kBonusMissions[i].event);
        SetBonusCleared(i);
        bool all = true;
        for (int k = 0; k < kBonusCount; ++k)
            all = all && BonusCleared(k);
        if (all)
            Event("bonus_all");
        g_LastMap.clear(); // told once for this clear
        return;
    }
}

void __fastcall ShellStartHook(uint8_t* shell, void*)
{
    ShellStarted();
    reinterpret_cast<void(__fastcall*)(uint8_t*, void*)>(uintptr_t(kShellStart))(shell, nullptr);
}

// --- The profile -------------------------------------------------------------------------------------------------

bool __fastcall LoadProfileHook(uint8_t* profile, void*, void* stream)
{
    const bool loaded = reinterpret_cast<bool(__fastcall*)(uint8_t*, void*, void*)>(uintptr_t(kLoadProfile))(profile,
        nullptr, stream);
    if (loaded) {
        LOG_INFO("Achievements: a saved game was loaded");
        rl_ach_save_loaded();
        g_HaveFacts = false; // what it already has was not earned now
    }
    return loaded;
}

bool ReadFacts(bool facts[FactCount])
{
    __try {
        const uint8_t* source = *reinterpret_cast<const uint8_t* const*>(uintptr_t(kProfileSource));
        const uint8_t* profile = source ? *reinterpret_cast<const uint8_t* const*>(source + 0x3C) : nullptr;
        if (!profile)
            return false;
        auto full = [profile](uint32_t combat, uint32_t force) {
            for (int i = 0; i < 5; ++i)
                if (*reinterpret_cast<const int32_t*>(profile + combat + i * 4) < 40000)
                    return false;
            for (int i = 0; i < 7; ++i)
                if (*reinterpret_cast<const int32_t*>(profile + force + i * 4) < 40000)
                    return false;
            return true;
        };
        facts[AnakinSkills] = full(0x60, 0x74);
        facts[ObiwanSkills] = full(0x98, 0xAC);
        facts[AllDuelists] = true;
        for (int slot = 2; slot < 9; ++slot)
            facts[AllDuelists] = facts[AllDuelists] && profile[0x2A8 + slot];
        facts[AllArenas] = true;
        for (int arena = 0; arena < 14; ++arena)
            facts[AllArenas] = facts[AllArenas] && profile[0x2BA + arena];
        facts[AllConceptArt] = true;
        for (int picture = 0; picture < 57; ++picture)
            facts[AllConceptArt] = facts[AllConceptArt] && (profile[0x2C8 + picture * 2] || profile[0x2C9 + picture * 2]);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void ProfileFrame()
{
    // A match online runs with the host's profile on both PCs: what it has is not this player's.
    if (kernel::SchedActive() || net::OnlineSession())
        return;
    bool facts[FactCount] = {};
    if (!ReadFacts(facts))
        return;
    for (int i = 0; i < FactCount; ++i)
        if (facts[i] && (!g_HaveFacts || !g_Facts[i]))
            Event(kFactEvents[i], !g_HaveFacts);
    std::memcpy(g_Facts, facts, sizeof(g_Facts));
    g_HaveFacts = true;
}

// --- Duels and two-player missions -------------------------------------------------------------------------------

// The fighter of a duel's slot (0, 1) while it stands; null once it is down.
bool FighterStands(int slot)
{
    __try {
        uint8_t* game = *reinterpret_cast<uint8_t**>(uintptr_t(kVersusGame));
        if (!game || !(*reinterpret_cast<uint32_t*>(game + 0xC) & 0x40000))
            return false;
        return reinterpret_cast<uint8_t*(__fastcall*)(uint8_t*, void*, int)>(uintptr_t(kVersusFighter))(game, nullptr,
            slot) != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The duel's round state (the game mode object's +0x240: 4 the fight, 5 the round's end); -1 without a duel.
int DuelRoundState()
{
    __try {
        const uint8_t* game = *reinterpret_cast<const uint8_t* const*>(uintptr_t(kVersusGame));
        if (!game || !(*reinterpret_cast<const uint32_t*>(game + 0xC) & 0x40000))
            return -1;
        return *reinterpret_cast<const int*>(game + 0x240);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

// Copies the name out; apart from ChosenFighter because __try does not go with objects to destroy.
void ReadChosenFighter(int slot, char (&text)[65])
{
    text[0] = 0;
    __try {
        const uint8_t* settings = *reinterpret_cast<const uint8_t* const*>(uintptr_t(kLaunchSettings));
        const char* name = settings ? *reinterpret_cast<const char* const*>(settings + 4 + slot * 4) : nullptr;
        if (name) {
            const size_t length = strnlen(name, 64);
            std::memcpy(text, name, length);
            text[length] = 0;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        text[0] = 0;
    }
}

// The class a duel's player chose (the launch settings' two names, +4 and +8).
std::string ChosenFighter(int slot)
{
    char text[65];
    ReadChosenFighter(slot, text);
    return text;
}

// The match's winner by the game's own count: 0 player 1, 1 player 2, -1 none yet.
int MatchWinner()
{
    __try {
        const uint8_t* settings = *reinterpret_cast<const uint8_t* const*>(uintptr_t(kLaunchSettings));
        if (!settings)
            return -1;
        const int half = *reinterpret_cast<const int*>(settings + 0x7C) / 2;
        const int first = *reinterpret_cast<const int*>(settings + 0x84);
        const int second = *reinterpret_cast<const int*>(settings + 0x88);
        return first > half ? 0 : second > half ? 1 : -1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

// Whether a duel's player (0, 1) is this PC's: online the host is player 1, the guest player 2; else both are.
bool PlayedHere(int player)
{
    return !net::OnlineActive() || net::OnlineStatus().host == (player == 0);
}

// Whether a duel's two fighters are both played (the launch settings' controllers +0x20 and +0x24: -1 the computer).
bool TwoPlayers()
{
    __try {
        const uint8_t* settings = *reinterpret_cast<const uint8_t* const*>(uintptr_t(kLaunchSettings));
        return settings && *reinterpret_cast<const int*>(settings + 0x20) >= 0 &&
            *reinterpret_cast<const int*>(settings + 0x24) >= 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The match won: online by this PC's player (a match the other player leaves has no winner), on one PC by either of
// its two players (not against the computer).
void MatchFrame(int state)
{
    const int winner = MatchWinner();
    if (state == 4 && winner < 0)
        g_MatchOpen = true;
    if (!g_MatchOpen || winner < 0)
        return;
    g_MatchOpen = false; // told once for this match
    const bool online = net::OnlineActive();
    LOG_INFO("Achievements: player %d won the match%s", winner + 1, online ? " online" : "");
    if (online && PlayedHere(winner))
        Event("online_duel_won");
    else if (!online && TwoPlayers())
        Event("local_duel_won");
}

void DuelFrame()
{
    const int state = DuelRoundState();
    if (state >= 0)
        MatchFrame(state);
    if (state == 4 && !g_DuelTold) {
        g_DuelTold = true;
        Event("duel_played");
    }
    if (g_RoundState == 4 && state == 5) {
        const bool first = FighterStands(0), second = FighterStands(1);
        if (first != second) {
            const std::string winner = ChosenFighter(first ? 0 : 1);
            LOG_INFO("Achievements: player %d (%s) won a duel's round", first ? 1 : 2, winner.c_str());
            if (PlayedHere(first ? 0 : 1) && _stricmp(winner.c_str(), "IYoda") == 0)
                Event("duel_won_yoda");
        }
    }
    g_RoundState = state;
}

void CoopFrame()
{
    if (!g_CoopMap || !PlayerInLevel())
        return;
    g_CoopOnline = net::OnlineActive();
    if (g_CoopTold)
        return;
    if (!g_ChallengeMode) {
        // the game's own flag for it (v_challengeMissionMode)
        __try {
            const uint8_t* settings = *reinterpret_cast<const uint8_t* const*>(uintptr_t(kLaunchSettings));
            g_ChallengeMode = settings && settings[0x8E] == 1;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        if (!g_ChallengeMode)
            return;
    }
    g_CoopTold = true;
    Event("coop_played");
}

bool IsCall(uint32_t site, uint32_t target)
{
    // the North American bytes: call rel32 (MatchesCode follows the PAL executable's own addresses)
    uint8_t bytes[5] = { 0xE8 };
    const int32_t rel = int32_t(NorthAmericaVa(target)) - int32_t(NorthAmericaVa(site) + 5);
    std::memcpy(bytes + 1, &rel, 4);
    return MatchesCode(site, bytes, sizeof(bytes));
}

} // namespace

void InstallAchievements(const std::wstring& saves)
{
    if (!g_Started) {
        g_Started = true;
        g_IniFile = saves + L"\\achievements.ini";
        rl_ach_set_info("highground", SWROTS_VERSION);
        const int connected = rl_ach_init("", nullptr, nullptr);
        LOG_INFO("Achievements: %s", connected ? "connected to RecompLauncher" : "RecompLauncher is not there; nothing is sent");
        // the last level started, kept for a start in a new process (ProcessReboot=1)
        wchar_t last[128] = {};
        GetPrivateProfileStringW(L"Session", L"LastMap", L"", last, 128, g_IniFile.c_str());
        for (const wchar_t* c = last; *c; ++c)
            g_LastMap += char(*c);
    }

    // The level this start runs.
    const std::string& arguments = kernel::LaunchArguments();
    const std::string map = Argument(arguments, "map:");
    g_ChallengeMode = false;
    g_CoopMap = false;
    g_CoopTold = false;
    g_DuelTold = false;
    g_MatchOpen = false;
    g_RoundState = -1;
    if (!map.empty() && map != "m_ep3_shell") {
        g_LastMap = map;
        g_CoopOnline = false;
        WritePrivateProfileStringW(L"Session", L"LastMap", std::wstring(map.begin(), map.end()).c_str(), g_IniFile.c_str());
        for (const char* mission : kCoopMissions)
            g_CoopMap = g_CoopMap || map == mission;
        g_ChallengeMode = g_CoopMap && Argument(arguments, "v_challengemissionmode:") == "1";
    }

    if (IsCall(kMissionUnlocksCallLast, kMissionUnlocks) && IsCall(kMissionUnlocksCallLeave, kMissionUnlocks)) {
        PatchCall(kMissionUnlocksCallLast, reinterpret_cast<const void*>(&MissionUnlocksHook), 5);
        PatchCall(kMissionUnlocksCallLeave, reinterpret_cast<const void*>(&MissionUnlocksHook), 5);
    } else {
        LOG_WARN("Achievements: the mission end's calls do not match; story missions are not told");
    }
    if (*reinterpret_cast<const uint32_t*>(uintptr_t(kShellStartSlot)) == kShellStart) {
        const uint32_t hook = uint32_t(uintptr_t(&ShellStartHook));
        PatchBytes(kShellStartSlot, &hook, 4);
    } else {
        LOG_WARN("Achievements: the shell's start is not where expected; bonus missions are not told");
    }
    if (IsCall(kLoadProfileCall, kLoadProfile))
        PatchCall(kLoadProfileCall, reinterpret_cast<const void*>(&LoadProfileHook), 5);
    else
        LOG_WARN("Achievements: the saved game's load does not match; a loaded game's unlocks count as earned");
}

void AchievementsFrame()
{
    if (!g_Started)
        return;
    rl_ach_frame();
    ProfileFrame();
    DuelFrame();
    CoopFrame();
}

void AchievementsCheatsOn()
{
    if (!g_Started)
        return;
    Event("cheater");
    rl_ach_casual("cheats");
}

} // namespace swrots::game
