// Order and early exits of the host calls around one game update and one turn of
// the main loop. The natives they reach are recorded, not run.
#include "lambo_guest_calls.h"
#include "recomp.h"
#include "../guest/launch_request.h"
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

static std::vector<std::string> calls;
static int reset_result = 0;
static int warp_result = 0;
static bool restart_result = false;

static gpr at(uint32_t address) { return static_cast<int32_t>(address); }

extern "C" {
int lambo_reset_tick(uint8_t*, recomp_context*) { calls.push_back("reset"); return reset_result; }
int lambo_warp_tick(uint8_t*) { calls.push_back("warp"); return warp_result; }
int lambo_warp_option(int option) { return -option; }
void lambo_savestate_tick(uint8_t*, recomp_context* ctx) { calls.push_back("save state"); ctx->r2 = 1; ctx->r29 = 0; }
void lambo_replay_dispatch_begin(uint8_t*) { calls.push_back("replay begin"); }
void lambo_replay_dispatch_end(uint8_t*) { calls.push_back("replay end"); }
void lambo_replay_input_tick(uint8_t*) { calls.push_back("replay input"); }
void lambo_driving_assists_tick(uint8_t*) { calls.push_back("assists"); }
void lambo_autopilot_tick(uint8_t*) { calls.push_back("autopilot"); }
void lambo_car_trace_tick(uint8_t*, recomp_context*) { calls.push_back("car trace"); }
void lambo_camera_sequence_probe(uint8_t*) { calls.push_back("camera probe"); }
void lambo_camera_control_tick(uint8_t*) { calls.push_back("camera control"); }
void lambo_physics_frame(uint8_t*) { calls.push_back("physics"); }
void lambo_settings_steps_tick(uint8_t*) { calls.push_back("settings steps"); }
void lambo_mod_frame(uint8_t*, recomp_context*) { calls.push_back("mod frame"); }
void lambo_car_card_draw(uint8_t*) { calls.push_back("car card"); }
void lambo_main_loop_idle(uint8_t*) { calls.push_back("idle"); }
}
namespace lambo::race { void publish(uint8_t*) { calls.push_back("race snapshot"); } }
namespace lambo::paint_shop { void tick(uint8_t*) { calls.push_back("paint shop"); } }
namespace lambo::course { void tick(uint8_t*) { calls.push_back("course"); } }
void lambo_records_tick(uint8_t*) { calls.push_back("records"); }
void lambo_viewer_tick(uint8_t*) { calls.push_back("viewer"); }
void lambo_ghost_tick(uint8_t*) { calls.push_back("ghost"); }
namespace lambo::restart {
bool tick(uint8_t*) { calls.push_back("restart"); return restart_result; }
void drop() { calls.push_back("restart dropped"); }
void observe(uint8_t*) { calls.push_back("restart watch"); }
}
namespace lambo::quick_race { void tick(uint8_t*) { calls.push_back("quick race"); } }
namespace lambo::weather { void tick(uint8_t*) { calls.push_back("weather"); } }
namespace lambo::sound { void tick(uint8_t*) { calls.push_back("sound"); } }
namespace lambo::showroom { void tick(uint8_t*) { calls.push_back("showroom"); } }
void lambo_achievements_game_tick(uint8_t*) { calls.push_back("achievements"); }

using Calls = std::vector<std::string>;
static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}

int main() {
    std::vector<uint8_t> memory(0x800000);
    uint8_t* rdram = memory.data();
    recomp_context ctx{};
    const auto run = [&](void (*seam)(uint8_t*, recomp_context*)) {
        calls.clear();
        ctx.r2 = 55;
        ctx.r29 = at(0x80700000);
        seam(rdram, &ctx);
        require(ctx.r29 == at(0x80700000), "a host service changed the guest's stack pointer");
        return static_cast<int>(ctx.r2);
    };
    require(run(lambo_frame_begin) == FRAME_RUN && calls == Calls{"reset", "quick race", "warp", "restart"}, "an ordinary update runs");
    restart_result = true;
    require(run(lambo_frame_begin) == FRAME_RESTART, "a quick restart makes the guest start the race again");
    warp_result = 1;
    require(run(lambo_frame_begin) == FRAME_LAUNCH && calls == Calls{"reset", "quick race", "warp", "restart dropped"},
            "a warp makes the guest start a race, and a restart asked for before it is of the old one");
    reset_result = 1;
    require(run(lambo_frame_begin) == FRAME_SKIP && calls == Calls{"reset"},
            "a pending reset skips the update before a warp");
    ctx.r4 = static_cast<gpr>(LAUNCH_LAPS);
    require(run(lambo_launch_option) == -LAUNCH_LAPS, "an option crosses in a0 and its value in v0");
    require(run(lambo_frame_run) == 55 &&
            calls == Calls{"save state", "replay begin", "car trace", "camera probe", "camera control", "physics", "paint shop", "course", "race snapshot", "records", "restart watch", "settings steps", "mod frame", "weather", "sound", "showroom", "achievements"},
            "an update that runs calls every service in order");

    calls.clear();
    lambo_car_card(rdram, &ctx);
    lambo_frame_end(rdram, &ctx);
    lambo_pads_read(rdram, &ctx);
    lambo_main_loop_wait(rdram, &ctx);
    require(calls == Calls{"car card", "viewer", "ghost", "replay end", "assists", "autopilot", "replay input", "idle"},
            "assists see the controllers before a replay records or replaces them");
    std::cout << "PASS frame seams\n";
}
