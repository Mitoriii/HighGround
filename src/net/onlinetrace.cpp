// The online tests' recorder (see onlinetrace.h).

#include "net/onlinetrace.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "core/log.h"
#include "d3d/recorder.h"
#include "game/versus.h"
#include "input/controls.h"
#include "net/duelstate.h"
#include "net/props.h"

namespace swrots::net {

namespace {

uint32_t g_ShotEvery = 900; // states between two screenshots (some 15 s)

FILE* OpenTrace()
{
    char on[8] = "";
    if (!GetEnvironmentVariableA("SWROTS_ONLINE_TRACE", on, sizeof(on)) || atoi(on) <= 0)
        return nullptr;
    if (atoi(on) > 1)
        g_ShotEvery = uint32_t(atoi(on));
    wchar_t path[MAX_PATH] = {}, instance[64] = {};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    GetEnvironmentVariableW(L"SWROTS_INSTANCE", instance, 64);
    std::wstring file = path;
    file = file.substr(0, file.find_last_of(L"\\/")) + L"\\logs\\online-trace." + instance + L".csv";
    FILE* out = _wfopen(file.c_str(), L"wb");
    if (!out) {
        LOG_WARN("Online trace: the file could not be written");
        return nullptr;
    }
    std::fprintf(out, "ms,role,frame,state,round,clock,draws,ping");
    for (int i = 1; i <= 2; ++i)
        std::fprintf(out, ",seq%d,starts%d,ticks%d,x%d,y%d,z%d,fx%d,fz%d,dead%d,health%d,force%d,step%d,bolts%d,saber%d", i, i, i, i, i, i, i,
            i, i, i, i, i, i, i);
    std::fprintf(out, "\n");
    return out;
}

double NowMs() // (the same clock in both games: the PC's)
{
    LARGE_INTEGER now, frequency;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    return double(now.QuadPart) * 1000.0 / double(frequency.QuadPart);
}

bool ReadBytes(const uint8_t* object, uint32_t offset, void* out, size_t size)
{
    __try {
        std::memcpy(out, object + offset, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Whether a fighter's saber is thrown: [vfunc +0x29C (its hands)+0x1C] is its saber, [saber+0x7F8] its throw, whose
// first dword is 0 in the hand (the game's own throw, 0x2BCC80, goes the same way).
bool SaberThrown(uint8_t* fighter)
{
    __try {
        uint8_t* const* vtable = *reinterpret_cast<uint8_t* const* const*>(fighter);
        const uint8_t* hands = reinterpret_cast<uint8_t*(__fastcall*)(uint8_t*, void*)>(vtable[0x29C / 4])(fighter, nullptr);
        const uint8_t* saber = hands ? *reinterpret_cast<uint8_t* const*>(hands + 0x1C) : nullptr;
        const uint32_t* thrown = saber ? *reinterpret_cast<uint32_t* const*>(saber + 0x7F8) : nullptr;
        return thrown && *thrown != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace

void OnlineTraceFrame(bool host, uint32_t frame, uint32_t stateSeq, int clockTenths, uint32_t draws, int pingMs,
    uint8_t* const fighters[2])
{
    static FILE* out = OpenTrace();
    if (!out || !fighters[0] || !fighters[1])
        return;
    input::NoteTestLevel();
    std::fprintf(out, "%.2f,%s,%u,%u,%d,%d,%u,%d", NowMs(), host ? "host" : "guest", frame, stateSeq,
        game::VersusRoundState(), clockTenths, draws, pingMs);
    for (int i = 0; i < 2; ++i) {
        FighterState s;
        CaptureFighter(fighters[i], s);
        float place[3] = {}, facing[3] = {}, health = 0, force = 0;
        uint8_t dead = 0;
        ReadBytes(fighters[i], 0x180, place, sizeof(place)); // (the fields' offsets: duelstate.cpp's kFields)
        ReadBytes(fighters[i], 0x170, facing, sizeof(facing));
        ReadBytes(fighters[i], 0x12C, &dead, 1);
        ReadBytes(fighters[i], 0x130, &health, 4);
        ReadBytes(fighters[i], 0xA40, &force, 4);
        // the action's frame, and its lightning (0: none in the air) and its saber, thrown or not
        uint32_t step = 0, bolts = 0;
        ReadBytes(fighters[i], 0x310, &step, 4);
        ReadBytes(fighters[i], 0x1000, &bolts, 4);
        std::fprintf(out, ",%d,%u,%u,%.2f,%.2f,%.2f,%.3f,%.3f,%u,%.2f,%.2f,%u,%d,%d", s.seq, s.starts, s.ticks, place[0], place[1],
            place[2], facing[0], facing[2], dead, health, force, step, bolts != 0, SaberThrown(fighters[i]));
    }
    std::fprintf(out, "\n");
    if (frame % 30 == 0)
        std::fflush(out);
    if (!host)
        PropsTraceGuest(frame);
    static uint32_t shot = 0; // the same states in both games (the guest's: the first applied from there on)
    if (stateSeq / g_ShotEvery != shot) {
        shot = stateSeq / g_ShotEvery;
        char name[32];
        std::snprintf(name, sizeof(name), "sync-%05u", shot * g_ShotEvery);
        d3d::RequestScreenshot(name);
    }
}

} // namespace swrots::net
