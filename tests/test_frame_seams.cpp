// Order and early exits of the host calls around one game update and one turn of
// the main loop. The natives they reach are recorded, not run.
#include "lambo_guest_calls.h"
#include "recomp.h"
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

static std::vector<std::string> calls;
static int reset_result = 0;
static int warp_state = 0;   // state chosen by a warp, or 0

static gpr at(uint32_t address) { return static_cast<int32_t>(address); }
constexpr uint32_t kState = 0x800ce6acu, kTasks = 0x80098270u;

extern "C" {
int lambo_reset_tick(uint8_t*, recomp_context*) { calls.push_back("reset"); return reset_result; }
void lambo_warp_tick(uint8_t* rdram, recomp_context*) {
    calls.push_back("warp");
    if (warp_state) MEM_H(0, at(kState)) = static_cast<int16_t>(warp_state);
}
void lambo_savestate_tick(uint8_t*, recomp_context* ctx) { calls.push_back("save state"); ctx->r2 = 1; ctx->r29 = 0; }
void lambo_replay_dispatch_begin(uint8_t*) { calls.push_back("replay begin"); }
void lambo_replay_dispatch_end(uint8_t*) { calls.push_back("replay end"); }
void lambo_replay_input_tick(uint8_t*) { calls.push_back("replay input"); }
void lambo_driving_assists_tick(uint8_t*) { calls.push_back("assists"); }
void lambo_car_trace_tick(uint8_t*, recomp_context*) { calls.push_back("car trace"); }
void lambo_camera_sequence_probe(uint8_t*) { calls.push_back("camera probe"); }
void lambo_mod_frame(uint8_t*, recomp_context*) { calls.push_back("mod frame"); }
void lambo_car_card_draw(uint8_t*) { calls.push_back("car card"); }
void lambo_main_loop_idle(uint8_t*) { calls.push_back("idle"); }
}

using Calls = std::vector<std::string>;
static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}

int main() {
    std::vector<uint8_t> memory(0x800000);
    uint8_t* rdram = memory.data();
    recomp_context ctx{};
    const auto begin = [&](int state, int tasks) {
        MEM_H(0, at(kState)) = static_cast<int16_t>(state);
        MEM_H(0, at(kTasks)) = static_cast<int16_t>(tasks);
        calls.clear();
        ctx.r2 = 55;
        ctx.r29 = at(0x80700000);
        lambo_frame_begin(rdram, &ctx);
        require(ctx.r29 == at(0x80700000), "a host service changed the guest's stack pointer");
        return ctx.r2 != 0;
    };
    const Calls whole = {"reset", "warp", "save state", "replay begin", "car trace", "camera probe", "mod frame"};
    const Calls waiting = {"reset", "warp"};
    require(!begin(6, 2) && calls == whole, "an ordinary update runs every service in order");
    require(!begin(7, 0) && calls == whole, "a race loads once no menu frame is queued");
    require(begin(7, 1) && calls == waiting, "a race waits for queued menu frames and saves no state");
    warp_state = 7;
    require(begin(6, 1) && calls == waiting, "a warp into a race waits as well");
    warp_state = 0;
    reset_result = 1;
    require(begin(6, 0) && calls == Calls{"reset"}, "a pending reset skips the update before a warp");

    calls.clear();
    lambo_car_card(rdram, &ctx);
    lambo_frame_end(rdram, &ctx);
    lambo_pads_read(rdram, &ctx);
    lambo_main_loop_wait(rdram, &ctx);
    require(calls == Calls{"car card", "replay end", "assists", "replay input", "idle"},
            "assists see the controllers before a replay records or replaces them");
    std::cout << "PASS frame seams\n";
}
