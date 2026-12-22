// Host side of the guest calls made by guest/game_states.c, once per game update,
// and by guest/boot_loader.c, once per message loop turn. All run on the game
// thread. Order and failure behavior: docs/game-states-source.md.
#include "lambo_driving_assists_runtime.h"
#include "lambo_guest_calls.h"
#include "lambo_main_loop_idle.h"
#include "lambo_replay_runtime.h"
#include "lambo_reset.h"

extern "C" {
void lambo_warp_tick(uint8_t* rdram, recomp_context* ctx);
void lambo_savestate_tick(uint8_t* rdram, recomp_context* ctx);
void lambo_car_trace_tick(uint8_t* rdram, recomp_context* ctx);
void lambo_camera_sequence_probe(uint8_t* rdram);
void lambo_mod_frame(uint8_t* rdram, recomp_context* ctx);
void lambo_car_card_draw(uint8_t* rdram);
}

namespace {
constexpr int kLoadRace = 7;
int16_t half(uint8_t* rdram, uint32_t address) { return MEM_H(0, static_cast<gpr>(static_cast<int32_t>(address))); }

// State 7 replaces the menu's assets while up to two of its frames may still be
// queued for drawing. The main loop must keep receiving their completion
// messages, so the update is skipped, not blocked. docs/sky-panorama.md.
bool must_wait_for_menu_frames(uint8_t* rdram) {
    return half(rdram, 0x800ce6acu) == kLoadRace && half(rdram, 0x80098270u) > 0;
}
} // namespace

// Nonzero in v0 to skip this update. A warp may choose state 7, so the wait is
// checked after it. A save state is taken or loaded only for an update that runs.
extern "C" void lambo_frame_begin(uint8_t* rdram, recomp_context* ctx) {
    recomp_context host = *ctx;
    ctx->r2 = 1;
    if (lambo_reset_tick(rdram, &host)) return;
    lambo_warp_tick(rdram, &host);
    if (must_wait_for_menu_frames(rdram)) return;
    lambo_savestate_tick(rdram, &host);
    lambo_replay_dispatch_begin(rdram);
    lambo_car_trace_tick(rdram, &host);
    lambo_camera_sequence_probe(rdram);
    lambo_mod_frame(rdram, &host);
    ctx->r2 = 0;
}

extern "C" void lambo_car_card(uint8_t* rdram, recomp_context*) { lambo_car_card_draw(rdram); }

extern "C" void lambo_frame_end(uint8_t* rdram, recomp_context*) { lambo_replay_dispatch_end(rdram); }

// The controllers have been read and the guest has not used the result yet.
extern "C" void lambo_pads_read(uint8_t* rdram, recomp_context*) {
    lambo_driving_assists_tick(rdram);
    lambo_replay_input_tick(rdram);
}

extern "C" void lambo_main_loop_wait(uint8_t* rdram, recomp_context*) { lambo_main_loop_idle(rdram); }
