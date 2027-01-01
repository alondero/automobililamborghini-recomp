#include "lambo_course.h"

#include <algorithm>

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
constexpr int kRaceState = 8;

bool chosen = false;            // for the loaded race

gpr at(std::uint32_t address) { return static_cast<gpr>(static_cast<std::int32_t>(address)); }
int half(std::uint8_t* rdram, std::uint32_t address) { return MEM_H(0, at(address)); }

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
    return {track_of(half(rdram, kCircuit), lambo::wdc::installed_title(rdram)), half(rdram, kReversed) != 0, chosen,
            std::max(lambo::config::physics_rate(), lambo::config::native_tick_rate()), lambo::config::native_tick_rate()};
}

void tick(std::uint8_t* rdram) {
    mirrored.store(chosen && half(rdram, LAMBO_GUEST_GAME_STATE_ADDR) == kRaceState, std::memory_order_relaxed);
}

} // namespace lambo::course

using namespace lambo::course;

extern "C" void lambo_course_loaded(std::uint8_t* rdram) {
    const bool demo = half(rdram, LAMBO_GUEST_RACE_MODE_ADDR) == lambo::race::Demo;
    chosen = !demo && lambo::config::choice(lambo::config::Choice::Mirrored) == 1;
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
