// Host side of the physics calls made by guest/engine_update.c,
// guest/vehicle_physics.c and guest/wall_collision.c: the options that they ask for
// and the read-only telemetry that they report. Nothing here writes game records.
// docs/physics-rate.md and docs/physics-telemetry.md.
#include "lambo_physics.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iterator>
#include <mutex>
#include <utility>

#include "../guest/physics_options.h"
#include "lambo_config.h"
#include "lambo_guest_calls.h"
#include "lambo_mod_guest.h"
#include "lambo_vehicle.h"
#include "librecomp/overlays.hpp"

namespace {
constexpr int kPlayers = 4, kWheels = 4;
constexpr int kDemoMode = 4, kRaceState = 8;
constexpr int kGripPercent = 15;
// Fragile bridge: byte offsets into one vehicle record (LAMBO_VEHICLE_BASE + index *
// stride) for fields that LamboVehicleRecord leaves unnamed.
// - Layout, width and units:
//     kYawSine, kYawCosine  float32; sine and cosine of the turn per update
//     kContact              uint16; bits 4 to 7 are wheels 0 to 3 on the ground
//     kSurface              int16[4]; index into the materials of the track segment
//     kWheelRate            int16[4]; 14.694 for each unit of road speed per update
//     kTireGrip             float32[4]; 1 is a new tire
//     kTravel               int16[4]; -6144 to 6144, the stroke of the suspension
//     kLoad                 int16[4]; 8192 is a quarter of the car at rest
// - Byte order: guest big-endian; read only through MEM_W and MEM_H, which undo the
//   word swizzle of RDRAM. Never cast to a host struct.
// - Owner and timing: the game thread, in lambo_physics_publish(), after the last
//   step of the car and before the next car. Readers get a copy under a mutex.
// - Failure: an index outside the vehicle table publishes nothing.
//   A wrong offset would give wrong telemetry; nothing is written through these.
// - Evidence: guest/race_records.h, docs/vehicle-physics-source.md.
// - Replacement: named fields in LamboVehicleRecord, or a sample that guest code
//   fills through its own Vehicle type.
constexpr int kYawSine = 0x64, kYawCosine = 0x68, kContact = 0x84, kSurface = 0x86;
constexpr int kWheelRate = 0xC8, kTireGrip = 0xD0, kTravel = 0xE8, kLoad = 0xF0;

// The physics rewrites its four working wheels for every car: an offset from the car in three
// floats, then other values. They are still this car's when it is published.
constexpr std::uint32_t kWorkingWheels = 0x80098478u, kWorkingWheelSize = 0x2C;

constexpr gpr address(std::uint32_t value) { return static_cast<std::int32_t>(value); }

std::uint64_t now_ms() {
    using namespace std::chrono;
    return static_cast<std::uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

float as_float(gpr word) {
    const std::uint32_t bits = static_cast<std::uint32_t>(word);
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

// Reports of each car in this update. With ticks (guest/native_ticks.h) the cars take
// turns before the first one is published. Game thread only.
struct Reports {
    std::array<float, kWheels> slip{}, spin{};
    int wall_corners = 0;
    float wall_impact = 0, wall_slide = 0;
};
std::array<Reports, LAMBO_VEHICLE_CAPACITY> all_reports;

// now_vehicle of guest/guest_globals.h: a signed halfword, the record of the car being
// updated. The update loops set it; the physics does not change it.
constexpr std::uint32_t kNowVehicle = 0x80098398u;

struct Published {
    LamboVehicleTelemetry sample{};
    std::uint64_t time = 0;
    bool valid = false;
};
std::mutex mutex;
std::array<Published, kPlayers> published;
using lambo::physics::ComputerCar, lambo::physics::kFirstComputerChannel, lambo::physics::kLastChannel;
std::array<std::optional<ComputerCar>, kLastChannel - kFirstComputerChannel + 1> computer_cars; // game thread

Reports* reports_of_moving_car(std::uint8_t* rdram) {
    const auto index = static_cast<std::uint32_t>(MEM_H(0, address(kNowVehicle)));
    return index < all_reports.size() ? &all_reports[index] : nullptr;
}

int option(std::uint8_t* rdram, std::uint32_t kind) {
    namespace config = lambo::config;
    // The title screen's demo drives human cars and stays the original game.
    if (MEM_H(0, address(LAMBO_GUEST_RACE_MODE_ADDR)) == kDemoMode) return 0;
    if (kind == PHYSICS_STEP_SHIFT) {
        return config::physics_rate_index(config::physics_rate());
    }
    if (kind == PHYSICS_TICK_SHIFT) return config::physics_rate_index(config::native_tick_rate());
    switch (kind) {
    case PHYSICS_GRIP:
        return config::handling() == config::Handling::Grip ? kGripPercent
             : config::handling() == config::Handling::Loose ? -kGripPercent : 0;
    case PHYSICS_GLANCING_WALLS: return config::glancing_walls();
    default: return 0;
    }
}

LamboVehicleTelemetry read_vehicle(std::uint8_t* rdram, gpr vehicle, const Reports& reports) {
    using Record = LamboVehicleRecord;
    const auto real = [&](int offset) { return as_float(MEM_W(offset, vehicle)); };
    const float facing_x = real(offsetof(Record, facing_x)), facing_z = real(offsetof(Record, facing_z));
    const float x = real(offsetof(Record, velocity_x)), z = real(offsetof(Record, velocity_z));
    LamboVehicleTelemetry sample{};
    sample.speed = static_cast<std::int32_t>(MEM_W(offsetof(Record, speed), vehicle));
    sample.forward_speed = x * facing_x + z * facing_z;
    sample.side_speed = x * facing_z - z * facing_x;
    sample.vertical_speed = real(offsetof(Record, velocity_y));
    sample.yaw_rate = std::atan2(real(kYawSine), real(kYawCosine));
    sample.engine_speed = MEM_H(offsetof(Record, engine_speed), vehicle);
    sample.gear = MEM_H(offsetof(Record, gear_state), vehicle);
    sample.throttle = MEM_H(offsetof(Record, throttle_demand), vehicle) / 100.0f;
    const bool braking = MEM_H(offsetof(Record, brake_latch), vehicle) & 0x7fff;
    sample.brake = braking ? real(offsetof(Record, brake_demand)) / 16.0f : 0.0f;
    sample.steering = MEM_H(offsetof(Record, steering_demand), vehicle);
    sample.wall_corners = reports.wall_corners;
    sample.wall_impact = reports.wall_impact;
    sample.wall_slide = reports.wall_slide;
    const int contact = MEM_H(kContact, vehicle);
    for (int i = 0; i < kWheels; ++i) {
        LamboWheelTelemetry& wheel = sample.wheel[i];
        wheel.grounded = contact >> i & 1;
        wheel.surface = MEM_H(kSurface + i * 2, vehicle);
        wheel.load = MEM_H(kLoad + i * 2, vehicle) / 8192.0f;
        wheel.suspension = MEM_H(kTravel + i * 2, vehicle) / 6144.0f;
        wheel.roll_rate = MEM_H(kWheelRate + i * 2, vehicle);
        wheel.tire_grip = real(kTireGrip + i * 4);
        wheel.slip = reports.slip[i];
        wheel.spin = reports.spin[i];
    }
    return sample;
}

// (player, guest output, size in bytes) returns the bytes written. A mod that knows
// a shorter struct gets the fields it knows.
void get_telemetry(std::uint8_t* rdram, recomp_context* ctx) {
    static_assert(sizeof(LamboVehicleTelemetry) % 4 == 0 && alignof(LamboVehicleTelemetry) == 4);
    const std::uint32_t player = static_cast<std::uint32_t>(ctx->r4), output = static_cast<std::uint32_t>(ctx->r5);
    const std::uint32_t size = std::min<std::uint32_t>(static_cast<std::uint32_t>(ctx->r6),
                                                       sizeof(LamboVehicleTelemetry)) & ~3u;
    ctx->r2 = 0;
    if (player < 1 || player > kPlayers || size == 0 || !lambo::mods::guest_words(output, size)) return;
    std::array<std::uint32_t, sizeof(LamboVehicleTelemetry) / 4> words;
    {
        // No age limit: `update` tells the game thread whether the car has moved.
        std::lock_guard lock(mutex);
        if (!published[player - 1].valid) return;
        std::memcpy(words.data(), &published[player - 1].sample, sizeof(LamboVehicleTelemetry));
    }
    for (std::uint32_t i = 0; i < size; i += 4) MEM_W(i, address(output)) = static_cast<std::int32_t>(words[i / 4]);
    ctx->r2 = size;
}
}

namespace lambo::physics {

std::optional<LamboVehicleTelemetry> telemetry(int player) {
    if (player < 1 || player > kPlayers) return std::nullopt;
    std::lock_guard lock(mutex);
    const Published& entry = published[player - 1];
    if (!entry.valid || now_ms() - entry.time > kMaximumAgeMs) return std::nullopt;
    return entry.sample;
}

std::optional<LamboVehicleTelemetry> latest_sample(int player) {
    if (player < 1 || player > kPlayers) return std::nullopt;
    std::lock_guard lock(mutex);
    const Published& entry = published[player - 1];
    if (!entry.valid) return std::nullopt;
    return entry.sample;
}

std::optional<ComputerCar> computer_car(int channel) {
    if (channel < kFirstComputerChannel || channel > kLastChannel) return std::nullopt;
    return computer_cars[std::size_t(channel - kFirstComputerChannel)];
}

void reset_telemetry() {
    all_reports = {};
    computer_cars = {};
    std::lock_guard lock(mutex);
    published = {};
}

void register_telemetry_api() {
    recomp::overlays::register_base_export("lambo_get_vehicle_telemetry_v1", get_telemetry);
}

} // namespace lambo::physics

extern "C" void lambo_physics_frame(std::uint8_t* rdram) {
    if (MEM_H(0, address(LAMBO_GUEST_GAME_STATE_ADDR)) != kRaceState) lambo::physics::reset_telemetry();
}

// Guest ABI, game thread. Floats after a leading integer arrive as words in a1 to a3.
extern "C" void lambo_physics_option(std::uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = static_cast<gpr>(option(rdram, static_cast<std::uint32_t>(ctx->r4)));
}

extern "C" void lambo_physics_wheel(std::uint8_t* rdram, recomp_context* ctx) {
    const std::uint32_t wheel = static_cast<std::uint32_t>(ctx->r4);
    Reports* const reports = reports_of_moving_car(rdram);
    if (!reports || wheel >= kWheels) return;
    reports->slip[wheel] = as_float(ctx->r5);
    reports->spin[wheel] = as_float(ctx->r6);
}

// Keeps the hardest contact of the update's steps.
extern "C" void lambo_physics_wall(std::uint8_t* rdram, recomp_context* ctx) {
    const float impact = std::max(0.0f, -as_float(ctx->r5));
    Reports* const moving = reports_of_moving_car(rdram);
    if (!moving) return;
    Reports& reports = *moving;
    if (reports.wall_corners != 0 && impact <= reports.wall_impact) return;
    reports.wall_corners = static_cast<std::int32_t>(ctx->r4);
    reports.wall_impact = impact;
    reports.wall_slide = std::fabs(as_float(ctx->r6));
}

extern "C" void lambo_physics_publish(std::uint8_t* rdram, recomp_context* ctx) {
    const std::uint32_t index = static_cast<std::uint32_t>(ctx->r4);
    if (index < LAMBO_VEHICLE_CAPACITY) {
        const Reports reports = std::exchange(all_reports[index], {});
        const gpr vehicle = address(LAMBO_VEHICLE_BASE + index * std::uint32_t(sizeof(LamboVehicleRecord)));
        const int player = MEM_H(offsetof(LamboVehicleRecord, channel), vehicle);
        if (player >= 1 && player <= kPlayers) {
            const LamboVehicleTelemetry sample = read_vehicle(rdram, vehicle, reports);
            std::lock_guard lock(mutex);
            Published& entry = published[player - 1];
            const std::uint32_t update = entry.sample.update + 1;
            entry = {sample, now_ms(), true};
            entry.sample.update = update;
        } else if (player >= kFirstComputerChannel && player <= kLastChannel) {
            auto& car = computer_cars[std::size_t(player - kFirstComputerChannel)];
            const std::uint32_t update = car ? car->sample.update + 1 : 1;
            car = ComputerCar{read_vehicle(rdram, vehicle, reports)};
            car->sample.update = update;
            for (int i = 0; i < kWheels; ++i) for (int axis = 0; axis < 3; ++axis)
                car->ground[i][axis] = as_float(MEM_W(offsetof(LamboVehicleRecord, position) + axis * 4, vehicle)) +
                    as_float(MEM_W(axis * 4, address(kWorkingWheels + std::uint32_t(i) * kWorkingWheelSize)));
        }
    }
}
