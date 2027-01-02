#include "lambo_course.h"

#include <algorithm>
#include <array>
#include <bit>

#include "lambo_config.h"
#include "lambo_guest_calls.h"
#include "lambo_log.h"
#include "lambo_race_field.h"
#include "lambo_race_snapshot.h"
#include "lambo_vehicle.h"
#include "lambo_wdc_track.h"
#include "rt64_extended_gbi.h"

namespace lambo::course {
namespace {

// Fragile bridge: signed halfwords of the USA game, with the names of
// guest/guest_globals.h (tests/test_guest_globals.py compares them). Race setup writes the
// first two and the frame that is being drawn the third. Read on the game thread while it
// asks, never kept. Without them a race counts as circuit 1, forwards.
constexpr std::uint32_t kCircuit = 0x800CE794u;     // race_circuit, from 0
constexpr std::uint32_t kReversed = 0x800CE7A8u;    // race_reversed
constexpr std::uint32_t kView = 0x800CE6A6u;        // viewport, 1 to 4; 0 is the rear-view mirror
constexpr std::uint32_t kListEnd = 0x800A39CCu;     // display_list_cursor, an address in a word
constexpr std::uint32_t kPhase = 0x800CE6B0u;       // race_phase
constexpr std::uint32_t kPauseMenu = 0x800CE808u;   // pause_menu
constexpr int kRaceState = 8, kPlayers = 4;

// Port memory after the words of guest/native_ticks.h, where a save state keeps it. Each
// byte is a set of rates, one bit for each pair in kRates: those that the race began with,
// those of each player's lap so far, and those of the whole race. Zero is none yet.
constexpr std::uint32_t kRateSets = 0x809015F8u;
enum RateSet { Began, Laps, Race = Laps + kPlayers, kSets };
struct Rates { int physics, ticks; };
constexpr std::array<Rates, 6> kRates{{{30, 30}, {60, 30}, {60, 60}, {120, 30}, {120, 60}, {120, 120}}};

bool chosen = false;            // for the loaded race

gpr at(std::uint32_t address) { return static_cast<gpr>(static_cast<std::int32_t>(address)); }
int half(std::uint8_t* rdram, std::uint32_t address) { return MEM_H(0, at(address)); }
unsigned rates(std::uint8_t* rdram, int set) { return MEM_BU(set, at(kRateSets)); }
void set_rates(std::uint8_t* rdram, int set, unsigned value) { MEM_B(set, at(kRateSets)) = static_cast<std::int8_t>(value); }

unsigned rates_now() {
    const int ticks = lambo::config::native_tick_rate(), physics = std::max(lambo::config::physics_rate(), ticks);
    for (std::size_t i = 0; i < kRates.size(); ++i) if (kRates[i].physics == physics && kRates[i].ticks == ticks) return 1u << i;
    return 1;
}

// Several rates give nothing, and so does damaged memory.
std::optional<Key> key_of(std::uint8_t* rdram, unsigned set) {
    if (!std::has_single_bit(set) || set >= 1u << kRates.size()) return {};
    const Rates& rate = kRates[std::size_t(std::countr_zero(set))];
    return Key{track_of(half(rdram, kCircuit), lambo::wdc::installed_title(rdram)), half(rdram, kReversed) != 0, chosen, rate.physics, rate.ticks};
}

void reflect(std::uint8_t* rdram, bool on) {
    GfxCommand commands[2]{};
    gEXEnable(&commands[0]);
    gEXSetMirrorView(&commands[1], on);
    std::int32_t& cursor = MEM_W(0, at(kListEnd));
    for (const GfxCommand& command : commands) {
        MEM_W(0, static_cast<gpr>(cursor)) = static_cast<std::int32_t>(command.values.word0);
        MEM_W(4, static_cast<gpr>(cursor)) = static_cast<std::int32_t>(command.values.word1);
        cursor += 8;
    }
}

} // namespace

Key now(std::uint8_t* rdram) {
    const auto began = key_of(rdram, rates(rdram, Began));
    return began ? *began : *key_of(rdram, rates_now());
}

std::optional<Key> of_lap(std::uint8_t* rdram, int player) {
    const unsigned set = rates(rdram, Laps + player);
    return set ? key_of(rdram, set) : now(rdram);
}

std::optional<Key> of_race(std::uint8_t* rdram) {
    const unsigned set = rates(rdram, Race);
    return set ? key_of(rdram, set) : now(rdram);
}

void lap_over(std::uint8_t* rdram, int player) { set_rates(rdram, Laps + player, 0); }

void tick(std::uint8_t* rdram) {
    const bool race = half(rdram, LAMBO_GUEST_GAME_STATE_ADDR) == kRaceState;
    mirrored.store(chosen && race, std::memory_order_relaxed);
    // A rate that is tried in the pause menu has moved no car.
    if (!race || half(rdram, kPhase) != lambo::race::Racing || half(rdram, kPauseMenu) != 0) return;
    for (int set = Laps; set < kSets; ++set) set_rates(rdram, set, rates(rdram, set) | rates_now());
}

} // namespace lambo::course

using namespace lambo::course;

extern "C" void lambo_course_loaded(std::uint8_t* rdram) {
    const bool demo = half(rdram, LAMBO_GUEST_RACE_MODE_ADDR) == lambo::race::Demo;
    chosen = !demo && lambo::config::choice(lambo::config::Choice::Mirrored) == 1;
    for (int set = Laps; set < kSets; ++set) set_rates(rdram, set, 0);
    set_rates(rdram, Began, rates_now());
    tick(rdram);
    if (!demo) LAMBO_LOG_INFO("course", "race on %s\n", text(now(rdram)).c_str());
}

// Before the sky of each view. The pit stop is a picture of its own: the stick moves things
// across it, and left must stay left.
extern "C" void lambo_course_view_begin(std::uint8_t* rdram) {
    const int view = half(rdram, kView);
    if (!mirrored.load(std::memory_order_relaxed) || view < 1) return;
    reflect(rdram, half(rdram, LAMBO_RACER_FIELD(view, pit_view)) == 0);
}

extern "C" void lambo_course_views_end(std::uint8_t* rdram) {
    if (mirrored.load(std::memory_order_relaxed)) reflect(rdram, false);
}

extern "C" void lambo_is_mirrored(std::uint8_t*, recomp_context* ctx) {
    ctx->r2 = mirrored.load(std::memory_order_relaxed);
}
