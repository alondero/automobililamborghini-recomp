#pragma once
#include <cstdint>
#include <optional>

#include "lambo/telemetry.h"

namespace lambo::physics {

// The last sample of a player, 1 to 4. Safe on any thread: it returns a copy.
// Empty before the player's first update in a race, after the race, and once the
// sample is older than kMaximumAgeMs, as in the pause menu.
inline constexpr std::uint64_t kMaximumAgeMs = 150;
std::optional<LamboVehicleTelemetry> telemetry(int player);
// The same without the age limit, for the game thread, where `update` tells whether
// the car has moved and a slow computer must not change the result.
std::optional<LamboVehicleTelemetry> latest_sample(int player);

// A computer car, for the effects of the port. Mods do not see it.
struct ComputerCar {
    LamboVehicleTelemetry sample{};
    float ground[4][3]{}; // where each tire meets the road, world units
};
inline constexpr int kFirstComputerChannel = 5, kLastChannel = 24;
std::optional<ComputerCar> computer_car(int channel); // game thread only

void reset_telemetry();
void register_telemetry_api();

} // namespace lambo::physics

// Game thread, once per dispatch: drops the samples outside a race.
extern "C" void lambo_physics_frame(std::uint8_t* rdram);
