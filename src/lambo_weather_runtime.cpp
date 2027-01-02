// Game-thread side of the weather and time of day: which one the running race has, its fog in
// guest memory, and the answers for the computer drivers. docs/weather.md.
#include "lambo_weather_runtime.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <iterator>

#include "lambo_config.h"
#include "lambo_guest_calls.h"
#include "lambo_log.h"
#include "lambo_race_snapshot.h"
#include "lambo_rivals.h"
#include "lambo_track.h"
#include "lambo_weather.h"
#include "recomp.h"

namespace lambo::weather {
namespace {
constexpr std::uint32_t kFog = 0x800A39C0u;   // near and far as s16, then three colour bytes
constexpr int kLapsWithoutEnd = 3;            // a time trial goes from day to night in as many

gpr at(std::uint32_t address) { return static_cast<gpr>(static_cast<std::int32_t>(address)); }

bool fog_written = false;                     // guest memory holds a fog of ours
float race_done = 0;                          // of a changing race, 0 to 1
int race_counted = -1;

// The game's own fog for this race. With "Clearer fog" a race of three or four players has
// the fog of one player.
bool track_fog(std::uint8_t* rdram, Fog& result) {
    const auto header = static_cast<std::uint32_t>(MEM_W(0, at(LAMBO_GUEST_TRACK_HEADER_ADDR)));
    if (header < 0x80000000u || header > 0x80800000u - sizeof(LamboTrackHeader)) return false;
    const bool split = MEM_H(0, at(0x800CE6A4u)) >= 3 && !lambo::config::widescreen_fog_match();
    const gpr row = at(header + std::uint32_t(offsetof(LamboTrackHeader, environments) + (split ? 2 : 0) * sizeof(LamboEnvironment)));
    result = {MEM_H(offsetof(LamboEnvironment, near_fog), row), MEM_H(offsetof(LamboEnvironment, far_fog), row),
              MEM_BU(offsetof(LamboEnvironment, fog_color), row), MEM_BU(offsetof(LamboEnvironment, fog_color) + 1, row),
              MEM_BU(offsetof(LamboEnvironment, fog_color) + 2, row)};
    return result.near_plane < result.far_plane;
}

void write_fog(std::uint8_t* rdram, const Fog& fog) {
    MEM_H(0, at(kFog)) = std::int16_t(fog.near_plane);
    MEM_H(2, at(kFog)) = std::int16_t(fog.far_plane);
    MEM_B(4, at(kFog)) = std::int8_t(fog.red);
    MEM_B(5, at(kFog)) = std::int8_t(fog.green);
    MEM_B(6, at(kFog)) = std::int8_t(fog.blue);
}

// The share of the race that the leading player has driven. It never goes back.
float progress() {
    static const char* fixed = std::getenv("LAMBO_WEATHER_TIME"); // docs/weather.md
    if (fixed) return std::clamp(float(std::atof(fixed)), 0.0f, 1.0f);
    const lambo::race::Snapshot race = lambo::race::latest();
    if (!race.valid) return race_done;
    const bool fresh = race.race != race_counted;
    if (fresh) {
        race_counted = race.race;
        race_done = 0;
    }
    float percent = 0;
    for (int i = 0; i < race.players && i < lambo::race::kPlayers; ++i)
        if (const int car = race.player[std::size_t(i)].car; car >= 0) percent = std::max(percent, race.cars[std::size_t(car)].progress);
    const float target = std::clamp(percent / (100.0f * float(race.laps > 0 ? race.laps : kLapsWithoutEnd)), 0.0f, 1.0f);
    // The game counts in steps of its waypoints; the light must not.
    if (target > race_done) race_done = fresh ? target : std::min(target, race_done + std::max(0.0002f, (target - race_done) * 0.05f));
    return race_done;
}
} // namespace

Settings settings() {
    namespace port = lambo::config;
    Settings result;
    result.race = Choice(port::choice(port::Choice::Weather));
    for (int i = 0; i < kRounds; ++i) result.rounds[std::size_t(i)] = RoundChoice(port::choice(port::weather_round(i)));
    constexpr RainStyle kStyles[] = {RainStyle::Modern, RainStyle::Retro, RainStyle::Off};
    result.rain = {kStyles[std::clamp(port::choice(port::Choice::RainStyle), 0, int(std::size(kStyles)) - 1)], int(std::lround(port::rain_amount() * 100)), port::rain_droplets()};
    return result;
}

void tick(std::uint8_t* rdram) {
    const bool racing = MEM_H(0, at(0x800CE6ACu)) == 8;
    Settings chosen;
    Choice choice = Choice::Original;
    if (racing) {
        chosen = settings();
        choice = resolve(chosen, MEM_H(0, at(0x800CE6B4u)), MEM_H(0, at(0x800CE6A4u)), MEM_H(0, at(0x800CE6BAu)));
    }
    Fog track;
    if (choice == Choice::Original || !track_fog(rdram, track)) {
        // The next race loads its own fog, so only a running one needs it back.
        if (fog_written && racing && track_fog(rdram, track)) write_fog(rdram, track);
        fog_written = false;
        clear_chosen();
        return;
    }
    const State state = state_of(choice, choice == Choice::Changing ? progress() : 0.0f);
    write_fog(rdram, fog(track, state));
    if (!fog_written) LAMBO_LOG_INFO("weather", "choice=%d warm=%.2f dark=%.2f wet=%d\n", int(choice), state.warm, state.dark, int(state.wet));
    fog_written = true;
    set_chosen(state, rain_word(chosen.rain, state));
}

} // namespace lambo::weather

// The speed above which a computer car brakes for a turn: the table's value in f12, the one
// to use in f0. The table is the game's or a mod's, and the port's own weather goes first. Skill comes last.
extern "C" void lambo_ai_turn_speed(uint8_t* rdram, recomp_context* ctx) {
    const auto now = lambo::weather::now(rdram);
    const float speed = now.chosen ? lambo::weather::ai_turn_speed(ctx->f12.fl, now.state) : ctx->f12.fl;
    ctx->f0.fl = lambo::rivals::turn_speed(speed, lambo::rivals::skill(rdram));
}

// How long a computer driver's mistake lasts: the table's value in a0, the one to use in v0.
extern "C" void lambo_ai_mistake_ticks(uint8_t* rdram, recomp_context* ctx) {
    const auto now = lambo::weather::now(rdram);
    const auto authored = static_cast<int32_t>(ctx->r4);
    const int ticks = now.chosen ? lambo::weather::ai_mistake_ticks(authored, now.state) : authored;
    ctx->r2 = static_cast<gpr>(static_cast<int32_t>(lambo::rivals::mistake_ticks(ticks, lambo::rivals::skill(rdram))));
}
