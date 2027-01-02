// Host side of the guest calls made by guest/game_states.c, once per game update,
// and by guest/boot_loader.c, once per message loop turn. All run on the game
// thread. Order and failure behavior: docs/game-states-source.md.
#include "lambo_course.h"
#include "lambo_driving_assists_runtime.h"
#include "lambo_guest_calls.h"
#include "lambo_autopilot.h"
#include "lambo_main_loop_idle.h"
#include "lambo_paint_shop.h"
#include "lambo_quick_race.h"
#include "lambo_quick_restart.h"
#include "lambo_race_snapshot.h"
#include "lambo_showroom.h"
#include "lambo_replay_runtime.h"
#include "lambo_reset.h"
#include "lambo_sound_runtime.h"
#include "lambo_weather_runtime.h"
#include "../guest/launch_request.h"

void lambo_achievements_game_tick(uint8_t* rdram);
void lambo_records_tick(uint8_t* rdram);
void lambo_ghost_tick(uint8_t* rdram);
void lambo_viewer_tick(uint8_t* rdram);

extern "C" {
int lambo_warp_option(int option);
int lambo_warp_tick(uint8_t* rdram);
void lambo_savestate_tick(uint8_t* rdram, recomp_context* ctx);
void lambo_car_trace_tick(uint8_t* rdram, recomp_context* ctx);
void lambo_camera_control_tick(uint8_t* rdram);
void lambo_camera_sequence_probe(uint8_t* rdram);
void lambo_mod_frame(uint8_t* rdram, recomp_context* ctx);
void lambo_physics_frame(uint8_t* rdram);
void lambo_settings_steps_tick(uint8_t* rdram);
void lambo_car_card_draw(uint8_t* rdram);
}

// An enum frame_order in v0. The guest starts a requested race and checks for
// queued menu frames before it goes on to lambo_frame_run().
extern "C" void lambo_frame_begin(uint8_t* rdram, recomp_context* ctx) {
    recomp_context host = *ctx;
    ctx->r2 = FRAME_SKIP;
    if (lambo_reset_tick(rdram, &host)) return;
    lambo::quick_race::tick(rdram);
    if (lambo_warp_tick(rdram)) {
        lambo::restart::drop();
        ctx->r2 = FRAME_LAUNCH;
        return;
    }
    ctx->r2 = lambo::restart::tick(rdram) ? FRAME_RESTART : FRAME_RUN;
}

// One enum launch_option in a0, its value in v0.
extern "C" void lambo_launch_option(uint8_t*, recomp_context* ctx) {
    ctx->r2 = static_cast<gpr>(lambo_warp_option(static_cast<int32_t>(ctx->r4)));
}

// The update will run. A save state taken or loaded here is of a whole update.
extern "C" void lambo_frame_run(uint8_t* rdram, recomp_context* ctx) {
    recomp_context host = *ctx;
    lambo_savestate_tick(rdram, &host);
    lambo_replay_dispatch_begin(rdram);
    lambo_car_trace_tick(rdram, &host);
    lambo_camera_sequence_probe(rdram);
    lambo_camera_control_tick(rdram);
    lambo_physics_frame(rdram);
    lambo::paint_shop::tick(rdram);
    lambo::course::tick(rdram);
    lambo::race::publish(rdram);
    lambo_records_tick(rdram);
    lambo::restart::observe(rdram);
    lambo_settings_steps_tick(rdram);
    lambo_mod_frame(rdram, &host);
    lambo::weather::tick(rdram);
    lambo::sound::tick(rdram);
    lambo::showroom::tick(rdram);
    lambo_achievements_game_tick(rdram);
}

extern "C" void lambo_car_card(uint8_t* rdram, recomp_context*) { lambo_car_card_draw(rdram); }

extern "C" void lambo_frame_end(uint8_t* rdram, recomp_context*) {
    // First, because it gives the race its own records back.
    lambo_viewer_tick(rdram);
    lambo_ghost_tick(rdram);
    lambo_replay_dispatch_end(rdram);
}

// The controllers have been read and the guest has not used the result yet.
extern "C" void lambo_pads_read(uint8_t* rdram, recomp_context*) {
    lambo_driving_assists_tick(rdram);
    lambo_autopilot_tick(rdram);
    lambo_replay_input_tick(rdram);
}

extern "C" void lambo_main_loop_wait(uint8_t* rdram, recomp_context*) { lambo_main_loop_idle(rdram); }
