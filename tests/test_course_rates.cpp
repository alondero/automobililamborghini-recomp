// Which rates a lap and a race were driven at: src/lambo_course.cpp. The player can change
// them at any time, and only laps of one rate can be compared.
#include <cstdio>
#include <string>
#include <vector>

#include "lambo_config.h"
#include "lambo_course.h"
#include "lambo_guest_calls.h"
#include "lambo_vehicle.h"
#include "lambo_wdc_track.h"

using namespace lambo;
extern "C" void lambo_course_loaded(std::uint8_t* rdram);

namespace {
int failures = 0, physics = 30, ticks = 30;
std::vector<std::uint8_t> memory(0x924000);
std::uint8_t* const rdram = memory.data();
void check(bool condition, const std::string& message) {
    if (condition) return;
    ++failures;
    std::fprintf(stderr, "FAIL %s\n", message.c_str());
}
void half(std::uint32_t address, int value) { MEM_H(0, static_cast<gpr>(static_cast<std::int32_t>(address))) = std::int16_t(value); }
constexpr std::uint32_t kPhase = 0x800CE6B0, kPauseMenu = 0x800CE808;
enum { kCountdown = 2, kRacing = 3 };
void drive(int updates = 3) { for (int i = 0; i < updates; ++i) course::tick(rdram); }
void rate(int cars, int game) { physics = cars, ticks = game; }
void begin() {
    half(LAMBO_GUEST_GAME_STATE_ADDR, 8);
    half(kPauseMenu, 0);
    half(kPhase, kCountdown);
    lambo_course_loaded(rdram);
    drive();
    half(kPhase, kRacing);
    drive();
}
std::string lap(int player = 0) { const auto key = course::of_lap(rdram, player); return key ? course::text(*key) : "none"; }
std::string race() { const auto key = course::of_race(rdram); return key ? course::text(*key) : "none"; }
} // namespace

namespace lambo::config {
int physics_rate() { return physics; }
int native_tick_rate() { return ticks; }
int choice(Choice) { return 0; }
}
std::string lambo::wdc::installed_title(std::uint8_t*) { return {}; }

int main() {
    const std::string names[] = {"circuit-1", "circuit-1/60hz", "circuit-1/60hz/60ticks", "circuit-1/120hz", "circuit-1/120hz/60ticks", "circuit-1/120hz/120ticks"};
    const int pairs[][2] = {{30, 30}, {60, 30}, {60, 60}, {120, 30}, {120, 60}, {120, 120}};
    for (int i = 0; i < 6; ++i) {
        rate(pairs[i][0], pairs[i][1]);
        begin();
        check(lap() == names[i] && race() == names[i] && course::text(course::now(rdram)) == names[i], "a race at " + names[i]);
    }
    rate(30, 120);
    begin();
    check(lap() == names[5], "the cars never move less often than the game");

    rate(120, 120);
    begin();
    rate(30, 30);
    check(lap() == names[5], "a change before the line has moved no car yet");
    drive(1);
    check(lap() == "none" && race() == "none", "most of a lap at 120 Hz is no lap at 30 Hz");
    check(course::text(course::now(rdram)) == names[5], "the lap to beat is that of the rate at the start");
    course::lap_over(rdram, 0);
    drive();
    check(lap() == names[0] && lap(1) == "none" && race() == "none", "the next lap of this player has one rate again");

    begin();
    half(kPauseMenu, 1);
    rate(60, 60);
    drive();
    rate(30, 30);
    half(kPauseMenu, 0);
    drive();
    check(lap() == names[0] && race() == names[0], "a rate that is only tried in the pause menu changes nothing");

    // A state from a lap at 60 Hz, loaded at 30 Hz.
    rate(60, 60);
    begin();
    const auto saved = memory;
    rate(30, 30);
    begin();
    memory = saved;
    drive();
    check(lap() == "none", "a saved state brings the rates of its lap");

    std::puts(failures ? "course rates: failed" : "course rates: all checks passed");
    return failures != 0;
}
