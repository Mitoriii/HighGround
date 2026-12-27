#pragma once
// Tests (tools/online_test.py): SWROTS_ONLINE_TRACE=1 writes what this game's two fighters are at every frame of an
// online level to logs\online-trace.<instance>.csv, with the number of the host's state it is (the host's: the one
// just sent; the guest's: the last one applied), so that two games on one PC can be compared state by state. Both
// also take a screenshot (sync-<state>.png) at the same states: every 900, or as many as the variable says when it is
// above 1. Off, and nothing done, without the variable.

#include <cstdint>

namespace swrots::net {

void OnlineTraceFrame(bool host, uint32_t frame, uint32_t stateSeq, int clockTenths, uint32_t draws, int pingMs,
    uint8_t* const fighters[2]);

} // namespace swrots::net
