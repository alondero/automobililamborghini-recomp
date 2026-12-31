// Quick restart: when the host lets a request through, and what the guest then does.
// docs/quick-restart.md. The running game is scenarios/quick-restart.json.
#include "lambo_config.h"
#include "lambo_guest_calls.h"
#include "lambo_quick_restart.h"
#include "lambo_race_snapshot.h"
#include "lambo_vehicle.h"
#include "recomp.h"
#include "../guest/launch_request.h"
#include "../guest/flow_seam.h"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

extern "C" void func_800028D0(uint8_t*, recomp_context*);
static bool setting = true;
static std::vector<std::string> calls;
namespace lambo::config { int choice(Choice which) { return which == Choice::QuickRestart && setting; } }
namespace lambo::race { Snapshot latest() { return {}; } }

namespace {
constexpr uint32_t kState = LAMBO_GUEST_GAME_STATE_ADDR, kPhase = 0x800CE6B0u, kMode = 0x800CE6B4u, kRound = 0x800CE6BAu, kPause = 0x800CE808u;
gpr at(uint32_t address) { return static_cast<int32_t>(address); }
void require(bool condition, const std::string& message) {
    if (!condition) { std::cerr << "FAIL " << message << '\n'; std::exit(1); }
}
void note(const char* name) { calls.push_back(name); }
}

extern "C" {
#define SERVICE(name) void name(uint8_t*, recomp_context*) { note(#name); }
SERVICE(func_80008ECC) SERVICE(func_80009008) SERVICE(func_80038520) SERVICE(func_80038598)
SERVICE(func_80038794) SERVICE(func_80038818) SERVICE(func_80038BD8) SERVICE(func_80038C88)
SERVICE(func_80038CD4) SERVICE(func_80038D20) SERVICE(func_80038D6C) SERVICE(func_8004DCC0)
SERVICE(boot_pad_apply_calibration) SERVICE(func_800030F8) SERVICE(func_800674C0) SERVICE(func_80067658)
SERVICE(func_800676B4) SERVICE(func_80067720) SERVICE(func_80006018) SERVICE(func_80079680)
SERVICE(lambo_car_card) SERVICE(lambo_frame_end) SERVICE(lambo_frame_run)
void lambo_flow_seam(uint8_t*, recomp_context* ctx) {
    require(static_cast<int32_t>(ctx->r4) == FLOW_SEAM_RACE_RESTART, "the host learns that the race restarts");
    note("restart seam");
}
void lambo_frame_begin(uint8_t* rdram, recomp_context* ctx) { ctx->r2 = lambo::restart::tick(rdram) ? FRAME_RESTART : FRAME_RUN; }
void lambo_music_refresh(uint8_t*, recomp_context* ctx) { ctx->r2 = static_cast<gpr>(-1); }
void lambo_skip_copyright_screen(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }
void lambo_launch_option(uint8_t*, recomp_context*) { std::abort(); }
void switch_error(const char*, uint32_t, uint32_t) { std::abort(); }
recomp_func_t* get_function(int32_t) { std::abort(); }
}

int main() {
    std::vector<uint8_t> memory(0x1000000);
    uint8_t* rdram = memory.data();
    const auto race = [&](int mode, int phase, int round, int pause = 0) {
        MEM_H(0, at(kState)) = 8;
        MEM_H(0, at(kMode)) = int16_t(mode);
        MEM_H(0, at(kPhase)) = int16_t(phase);
        MEM_H(0, at(kRound)) = int16_t(round);
        MEM_H(0, at(kPause)) = int16_t(pause);
    };
    const auto update = [&] {
        MEM_W(0, at(0x800a39cc)) = static_cast<int32_t>(0x80400000u);      // display list
        recomp_context ctx{};
        ctx.f_odd = &ctx.f0.u32h;
        ctx.r29 = at(0x807ff000u);
        calls.clear();
        func_800028D0(rdram, &ctx);
    };
    const auto restarted = [&] {
        lambo::restart::request();
        update();
        for (const auto& call : calls) if (call == "restart seam") return true;
        return false;
    };
    using namespace lambo::race;
    for (int mode : {int(TimeTrial), int(Arcade), int(SingleRace), int(Championship)})
        for (int again = 0; again < 5; ++again) {
            race(mode, Racing, 2);
            require(restarted(), "a race restarts, time after time");
            // Setup counts a championship round up again; the other modes keep their number.
            require(MEM_H(0, at(kRound)) == (mode == Championship ? 1 : 2), "the round stays");
            require(calls[0] == "func_800676B4" && calls[2] == "restart seam", "the sound stops first");
            require(MEM_H(0, at(kState)) == 8 && calls.back() == "lambo_frame_end", "the race is set up in the same update");
        }
    race(SingleRace, Countdown, 0);
    require(restarted(), "during the countdown too");
    race(SingleRace, Finished, 0);
    require(restarted(), "and after the finish");
    race(Arcade, TimeOut, 0);
    require(restarted(), "an arcade round that ran out of time");
    race(SingleRace, Racing, 0, 1);
    require(restarted(), "from the pause menu");

    race(Arcade, Finished, 1);
    require(!restarted(), "a won arcade round has paid out its time");
    race(Demo, Racing, 0);
    require(!restarted(), "not the demo");
    race(SingleRace, Leaving, 0);
    require(!restarted(), "not a race that is left");
    race(SingleRace, Racing, 0, 2);
    require(!restarted(), "not while the player looks at the cars");
    race(SingleRace, Racing, 0);
    MEM_H(0, at(kState)) = 6;
    require(!restarted(), "not in the menus");
    race(SingleRace, Racing, 0);
    update();
    require(MEM_H(0, at(kState)) == 8 && calls.size() < 6, "a request that was refused does not wait");
    lambo::restart::request();
    lambo::restart::drop();
    race(SingleRace, Countdown, 0);
    update();
    require(calls.size() < 6, "a race that starts from the menus does not start twice");
    setting = false;
    require(!restarted(), "not when it is turned off");
    std::cout << "PASS quick restart\n";
}
