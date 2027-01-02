// The replay in the running game, src/lambo_replay_viewer_runtime.cpp: the effects that it
// shows are those of its own race, whatever was watched before.
#include <cstdio>
#include <string>
#include <vector>

#include "../guest/watch_request.h"
#include "lambo_car_card.h"
#include "lambo_config.h"
#include "lambo_guest_calls.h"
#include "lambo_race_field.h"
#include "lambo_replay_viewer.h"
#include "lambo_vehicle.h"
#include "ultramodern/ultramodern.hpp"

using namespace lambo;

namespace {
int failures = 0;
std::vector<std::uint8_t> memory(0x924000);
std::uint8_t* const rdram = memory.data();
void check(bool condition, const std::string& message) {
    if (condition) return;
    ++failures;
    std::fprintf(stderr, "FAIL %s\n", message.c_str());
}
void half(std::uint32_t address, int value) { MEM_H(0, static_cast<gpr>(static_cast<std::int32_t>(address))) = std::int16_t(value); }
constexpr std::uint32_t kPhase = 0x800CE6B0, kTapeSize = 0x809015D4;
float ask(watch_request request) {
    recomp_context ctx{};
    ctx.r4 = gpr(request);
    lambo_watch(rdram, &ctx);
    return ctx.f0.fl;
}
// One car that slides along the road, or only stands there.
void drive(int updates, bool slides) {
    for (int i = 0; i < updates; ++i) {
        std::array<vfx::Car, vfx::kCars> cars{};
        cars[0].present = true;
        if (slides) {
            cars[0].speed = 150;
            cars[0].velocity = {0, 0, 130};
            for (vfx::Wheel& wheel : cars[0].wheels) wheel = {{0, 0, float(i) * 130}, true, 0, 1.0f, 10.0f};
        }
        viewer::record_effects(cars, {}, false);
        lambo_viewer_tick(rdram);
    }
}
std::size_t marks(watch_request request) {
    check(ask(request) == 1, "it opens");
    std::size_t most = 0;
    for (int i = 0; i < 250 && ask(WATCH_FRAME) == 1; ++i) {
        float ahead = 0;
        most = std::max(most, viewer::shown_effects(ahead).marks().size());
        lambo_viewer_tick(rdram);
    }
    return most;
}
void leave() {
    half(0x800A39E0, viewer::kB);
    ask(WATCH_FRAME);
    half(0x800A39E0, 0);
    ask(WATCH_FRAME);
    half(0x800CE808, 0);
}
} // namespace

namespace lambo::config {
int choice(Choice which) { return which == Choice::RaceReplay; }
std::filesystem::path app_config_dir() { return {}; }
}
namespace lambo::race {
Snapshot read_snapshot(std::uint8_t*) { return {}; }
Snapshot latest() { return {}; }
}
namespace lambo::car_card { const CarStats* stats_for_category(int) { return nullptr; } }
namespace ultramodern { std::uint32_t get_display_refresh_rate() { return 60; } }

int main() {
    half(LAMBO_GUEST_GAME_STATE_ADDR, 8);
    half(kPhase, race::Racing);
    half(0x800CE7AC, 1);
    half(LAMBO_VEHICLE_BASE, 8);    // the flag of a car

    lambo_viewer_race_setup();
    drive(100, true);
    check(marks(WATCH_REPLAY) > 50, "the slide leaves marks");
    leave();

    // The photo mode opens at the last update. This race is longer, so that is after the one
    // where the replay of the last race ended.
    lambo_viewer_race_setup();
    drive(120, false);
    check(marks(WATCH_PHOTO) == 0, "marks of the race before are on the road");
    leave();

    // A saved state from before the slide: the rest of the tape is another story.
    lambo_viewer_race_setup();
    drive(20, false);
    const auto saved = memory;
    drive(80, true);
    check(marks(WATCH_REPLAY) > 50, "the slide leaves marks again");
    leave();
    memory = saved;
    drive(110, false);
    check(marks(WATCH_PHOTO) == 0, "marks of what the saved state took back are on the road");

    std::puts(failures ? "replay in the game: failed" : "replay in the game: all checks passed");
    return failures != 0;
}
