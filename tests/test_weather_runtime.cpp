// The weather of a running race in guest memory: fog, the settings, an old weather mod, and
// the answers for the computer drivers.
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "lambo_config.h"
#include "lambo_guest_calls.h"
#include "lambo_mod_gameplay.h"
#include "lambo_race_snapshot.h"
#include "lambo_track.h"
#include "lambo_weather_runtime.h"
#include "recomp.h"

using namespace lambo::weather;

namespace {
std::array<int, std::size_t(lambo::config::Choice::Count)> choices{};
bool clearer_fog = true;
lambo::race::Snapshot snapshot;

void require(bool condition, const char* what) {
    if (condition) return;
    std::fprintf(stderr, "FAIL %s\n", what);
    std::exit(1);
}
void choose(Choice weather) { choices[std::size_t(lambo::config::Choice::Weather)] = int(weather); }
}

namespace lambo::config {
int choice(Choice setting) { return choices[std::size_t(setting)]; }
int number(Number) { return 100; }
double rain_amount() { return 0.7; }
bool rain_droplets() { return true; }
bool widescreen_fog_match() { return clearer_fog; }
}
namespace lambo::race { Snapshot latest() { return snapshot; } }

int main() {
    std::vector<std::uint8_t> memory(0x800000);
    std::uint8_t* rdram = memory.data();
    const auto half = [&](std::uint32_t address) -> std::int16_t& { return MEM_H(0, std::int32_t(address)); };
    const auto word = [&](std::uint32_t address) -> std::int32_t& { return MEM_W(0, std::int32_t(address)); };
    const auto fog_now = [&] {
        const gpr at = std::int32_t(0x800A39C0u);
        return Fog{MEM_H(0, at), MEM_H(2, at), MEM_BU(4, at), MEM_BU(5, at), MEM_BU(6, at)};
    };
    const auto put_fog = [&](std::uint32_t address, const Fog& fog) {
        const gpr at = std::int32_t(address);
        MEM_H(0, at) = std::int16_t(fog.near_plane); MEM_H(2, at) = std::int16_t(fog.far_plane);
        MEM_B(4, at) = std::int8_t(fog.red); MEM_B(5, at) = std::int8_t(fog.green); MEM_B(6, at) = std::int8_t(fog.blue);
    };
    constexpr Fog kOne{995, 1000, 57, 48, 55}, kSplit{960, 1000, 90, 91, 92};
    constexpr std::uint32_t kHeader = 0x80200000u, kEnvironments = kHeader + std::uint32_t(offsetof(LamboTrackHeader, environments));
    word(LAMBO_GUEST_TRACK_HEADER_ADDR) = std::int32_t(kHeader);
    put_fog(kEnvironments + 0x12, kOne);
    put_fog(kEnvironments + 2 * 0x1C + 0x12, kSplit);
    half(0x800CE6AC) = 8;  // a race runs
    half(0x800CE6B4) = 2;  // a single race
    half(0x800CE6A4) = 1;  // one player
    put_fog(0x800A39C0u, kOne);
    lambo_reset_mod_gameplay_bridges();

    // The default writes nothing at all.
    const std::vector<std::uint8_t> untouched = memory;
    for (int players = 1; players <= 4; ++players) for (int mode = 0; mode <= 4; ++mode) {
        std::vector<std::uint8_t> before = untouched;
        half(0x800CE6A4) = std::int16_t(players); half(0x800CE6B4) = std::int16_t(mode);
        before = memory;
        tick(rdram);
        require(memory == before, "original weather writes no guest memory");
        require(!now(rdram).chosen && now(rdram).state == State{}, "and there is no weather");
    }
    half(0x800CE6A4) = 1; half(0x800CE6B4) = 2;

    const auto answers = [&](float speed, int ticks) {
        recomp_context ctx{};
        ctx.f12.fl = speed;
        lambo_ai_turn_speed(rdram, &ctx);
        recomp_context other{};
        other.r4 = gpr(ticks);
        lambo_ai_mistake_ticks(rdram, &other);
        return std::pair{ctx.f0.fl, int(other.r2)};
    };
    require(answers(290, 40) == std::pair{290.0f, 40} && answers(1.5f, -3) == std::pair{1.5f, -3} && lambo_ai_maneuver_cap(rdram) == 100,
            "computer drivers are the game's own");

    choose(Choice::Wet);
    tick(rdram);
    require(fog_now() == Fog{930, 999, 64, 64, 70} && now(rdram).chosen && now(rdram).state.wet, "wet");
    require((lambo_rain_settings(rdram) & 3) == 2 && !lambo_night_active(rdram), "rain falls");
    require(answers(290, 40) == std::pair{220.0f, 20} && answers(240, 25) == std::pair{180.0f, 12} && lambo_ai_maneuver_cap(rdram) == 60,
            "computer drivers know about the rain");
    choose(Choice::WetNight);
    tick(rdram);
    require(lambo_night_active(rdram) && lambo_rain_settings(rdram) && now(rdram).state == State{0, 1, true}, "a wet night has both");

    // Back to the original in the middle of a race, and with three players.
    choose(Choice::Original);
    tick(rdram);
    require(fog_now() == kOne && !now(rdram).chosen && lambo_rain_settings(rdram) == 0, "the track's fog returns");
    half(0x800CE6A4) = 3;
    clearer_fog = false;
    choose(Choice::Changing);
    snapshot.valid = true; snapshot.race = 1; snapshot.players = 1; snapshot.laps = 3;
    snapshot.player[0].car = 0; snapshot.cars[0].progress = -4;
    tick(rdram);
    require(fog_now() == kSplit, "three players have the fog of their own row");
    clearer_fog = true;
    tick(rdram);
    require(fog_now() == kOne, "clearer fog is the fog of one player");
    half(0x800CE6A4) = 1;

    // A changing race follows the laps, and does not go back with the car.
    snapshot.cars[0].progress = 310;
    float dark = 0;
    int updates = 0;
    for (; now(rdram).state.dark < 1 && updates < 20000; ++updates) {
        tick(rdram);
        require(now(rdram).state.dark >= dark && now(rdram).state.dark - dark < 0.2f, "it gets dark without a jump");
        dark = now(rdram).state.dark;
    }
    require(updates < 20000, "the race ends at night");
    snapshot.cars[0].progress = 20;
    tick(rdram);
    require(now(rdram).state.dark == 1, "driving back does not bring the day back");
    snapshot.race = 2; snapshot.cars[0].progress = 0;
    tick(rdram);
    require(now(rdram).state == State{}, "a new race starts by day");

    // A championship round, and the demo.
    half(0x800CE6B4) = 3;
    choices[std::size_t(lambo::config::weather_round(4))] = int(RoundChoice::Night);
    choose(Choice::Sunset);
    half(0x800CE6BA) = 5;
    tick(rdram);
    require(now(rdram).state.dark == 1, "the fifth round is at night");
    half(0x800CE6BA) = 6;
    tick(rdram);
    require(now(rdram).state.warm == 1, "the sixth follows the setting for all races");
    half(0x800CE6B4) = 4;
    tick(rdram);
    require(!now(rdram).chosen && fog_now() == kOne, "the demo has the original weather");

    // An old weather mod: its words count while the port has no weather of its own.
    half(0x800CE6B4) = 2;
    choose(Choice::Original);
    tick(rdram);
    recomp_context ctx{};
    ctx.r4 = std::int32_t(0x80300000u);
    lambo_register_rain_v1(rdram, &ctx);
    word(0x80300000u) = 1 << 17;
    put_fog(0x800A39C0u, {850, 999, 7, 7, 11});
    tick(rdram);
    require(!now(rdram).chosen && now(rdram).state == State{0, 1, false} && fog_now().near_plane == 850, "the mod's night stays");
    require(answers(220, 20) == std::pair{220.0f, 20}, "and its driver tables");
    choose(Choice::Wet);
    tick(rdram);
    require(now(rdram).state == State{0, 0, true} && !lambo_night_active(rdram), "a choice in the settings goes first");

    half(0x800CE6AC) = 2;
    tick(rdram);
    require(!now(rdram).chosen && !now(rdram).state.wet, "menus have no weather");
    std::puts("PASS weather runtime");
}
