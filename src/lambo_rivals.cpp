#include "lambo_rivals.h"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "../guest/rival_options.h"
#include "lambo_config.h"
#include "lambo_guest_calls.h"
#include "lambo_log.h"
#include "lambo_race_field.h"

namespace lambo::rivals {
namespace {
// Fragile bridge: two signed halfwords of the race settings. Big-endian guest memory, read through MEM_H and MEM_HU only, on
// the game thread. A wrong address would give another grid or the original drivers; nothing is
// written. Evidence: guest/guest_globals.h. Replacement: arguments of
// the guest calls.
constexpr std::uint32_t kRaceMode = 0x800CE6B4u, kFieldSize = 0x800CE7ACu;
constexpr int kDemoMode = 4;

constexpr gpr address(std::uint32_t value) { return static_cast<std::int32_t>(value); }
bool demo(std::uint8_t* rdram) { return MEM_H(0, address(kRaceMode)) == kDemoMode; }

// The race setup has just drawn these from the game's own random numbers.
std::uint32_t seed(std::uint8_t* rdram) {
    std::uint32_t hash = 2166136261u;
    for (std::uint32_t channel = 0; channel < LAMBO_RACER_COUNT; ++channel)
        for (const std::uint32_t field : {LAMBO_RACER_FIELD(channel, wander_ticks), LAMBO_RACER_FIELD(channel, wander_step)})
            hash = (hash ^ MEM_HU(0, address(field))) * 16777619u;
    return hash;
}
} // namespace

float turn_speed(float speed, int skill) {
    return speed * (1.0f + float(std::clamp(skill, kMinSkill, kMaxSkill) - kNormalSkill) * 0.005f);
}

int mistake_ticks(int ticks, int skill) {
    if (skill == kNormalSkill || ticks <= 1) return ticks;
    return std::max(1, ticks * (2 * kNormalSkill - std::clamp(skill, kMinSkill, kMaxSkill)) / kNormalSkill);
}

std::array<int, kMostCars> grid(GridOrder order, int cars, std::uint32_t seed) {
    std::array<int, kMostCars> places{};
    std::iota(places.begin(), places.end(), 0);
    cars = std::clamp(cars, 0, kMostCars);
    if (order == GridOrder::Reverse) {
        std::reverse(places.begin(), places.begin() + cars);
    } else if (order == GridOrder::Random) {
        for (int last = cars - 1; last > 0; --last) {
            seed = seed * 1664525u + 1013904223u;
            std::swap(places[std::size_t(last)], places[(seed >> 16) % std::uint32_t(last + 1)]);
        }
    }
    return places;
}

int skill(std::uint8_t* rdram) {
    if (demo(rdram) || config::choice(config::Choice::AiPaceMode) == RIVAL_PACE_ORIGINAL) return kNormalSkill;
    return config::number(config::Number::AiSkill);
}
} // namespace lambo::rivals

// One enum rival_option in a0. An unknown option answers zero, the original game.
extern "C" void lambo_rival_option(uint8_t* rdram, recomp_context* ctx) {
    namespace port = lambo::config;
    int answer = 0;
    if (!lambo::rivals::demo(rdram)) {
        switch (static_cast<std::int32_t>(ctx->r4)) {
        case RIVAL_PACE_MODE: answer = port::choice(port::Choice::AiPaceMode); break;
        case RIVAL_SKILL: answer = lambo::rivals::skill(rdram) - lambo::rivals::kNormalSkill; break;
        case RIVAL_SLIPSTREAM: answer = port::choice(port::Choice::Slipstream); break;
        default: break;
        }
    }
    ctx->r2 = static_cast<gpr>(static_cast<std::int32_t>(answer));
}

// The place on the grid of the zero-based entrant in a0; place 0 is the back.
extern "C" void lambo_race_grid_place(uint8_t* rdram, recomp_context* ctx) {
    using namespace lambo;
    const auto entrant = static_cast<std::int32_t>(ctx->r4);
    const int cars = MEM_H(0, rivals::address(rivals::kFieldSize));
    ctx->r2 = static_cast<gpr>(entrant);
    if (rivals::demo(rdram) || entrant < 0 || entrant >= std::min(cars, rivals::kMostCars)) return;
    const auto order = rivals::GridOrder(config::choice(config::Choice::GridOrder));
    const auto places = rivals::grid(order, cars, rivals::seed(rdram));
    ctx->r2 = static_cast<gpr>(static_cast<std::int32_t>(places[std::size_t(entrant)]));
    if (entrant == 0 && order != rivals::GridOrder::Original)
        LAMBO_LOG_INFO("rivals", "grid order=%d cars=%d player place=%d\n", int(order), cars, places[0] + 1);
}
