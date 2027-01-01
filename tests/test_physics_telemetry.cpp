// The host side of the physics calls: which options reach the guest, and that the
// telemetry is a correct copy that ends with the race.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "lambo_physics.h"
#include "lambo_config.h"
#include "lambo_guest_calls.h"
#include "lambo_vehicle.h"
#include "librecomp/overlays.hpp"
#include "../guest/physics_options.h"
#include <cassert>
#include <cmath>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

static int rate = 30, tick_rate = 30;
static lambo::config::Handling handling = lambo::config::Handling::Original;
static bool walls;
namespace lambo::config {
int physics_rate() { return rate; }
int native_tick_rate() { return tick_rate; }
Handling handling() { return ::handling; }
bool glancing_walls() { return walls; }
}
static recomp_func_t* get_telemetry;
void recomp::overlays::register_base_export(const std::string& name, recomp_func_t* function) {
    assert(name == "lambo_get_vehicle_telemetry_v1");
    get_telemetry = function;
}

static std::vector<uint8_t> memory(0x924000, 0);
static uint8_t* rdram = memory.data();
static gpr at(uint32_t address) { return static_cast<int32_t>(address); }
static void half(uint32_t address, int value) { MEM_H(0, at(address)) = static_cast<int16_t>(value); }
static uint32_t bits(float value) { uint32_t word; std::memcpy(&word, &value, 4); return word; }
static void real(uint32_t address, float value) { MEM_W(0, at(address)) = static_cast<int32_t>(bits(value)); }
static int32_t call(recomp_func_t* function, uint32_t a = 0, uint32_t b = 0, uint32_t c = 0) {
    recomp_context ctx{};
    ctx.r4 = at(a); ctx.r5 = at(b); ctx.r6 = at(c);
    function(rdram, &ctx);
    return static_cast<int32_t>(ctx.r2);
}
static bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

int main() {
    using lambo::config::Handling;
    const auto option = [](int kind) { return call(lambo_physics_option, static_cast<uint32_t>(kind)); };
    half(LAMBO_GUEST_RACE_MODE_ADDR, 2);
    for (int kind = 0; kind < 4; ++kind) assert(option(kind) == 0);
    rate = 60; assert(option(PHYSICS_STEP_SHIFT) == 1);
    rate = 120; assert(option(PHYSICS_STEP_SHIFT) == 2);
    tick_rate = 60; assert(option(PHYSICS_TICK_SHIFT) == 1);
    tick_rate = 120; assert(option(PHYSICS_TICK_SHIFT) == 2);
    handling = Handling::Grip; assert(option(PHYSICS_GRIP) == 15);
    handling = Handling::Loose; assert(option(PHYSICS_GRIP) == -15);
    walls = true; assert(option(PHYSICS_GLANCING_WALLS) == 1);
    assert(option(77) == 0);
    half(LAMBO_GUEST_RACE_MODE_ADDR, 4);
    for (int kind = 0; kind < 4; ++kind) assert(option(kind) == 0);   // the demo stays original

    // Car 9 belongs to player 2, faces +x and moves right and forward.
    const uint32_t car = LAMBO_VEHICLE_BASE + 9 * sizeof(LamboVehicleRecord);
    half(LAMBO_GUEST_GAME_STATE_ADDR, 8);
    half(car + 0x0e, 2);
    real(car + 0x40, 1.0f);
    real(car + 0x64, std::sin(0.02f)); real(car + 0x68, std::cos(0.02f));
    real(car + 0x6c, 50.0f); real(car + 0x70, -3.0f); real(car + 0x74, -4.0f);
    half(car + 0x84, 0xf5);                 // wheels 0 and 2 down now; the high bits are the last plane
    half(car + 0x88, 3);
    MEM_W(0, at(car + 0x90)) = 54;
    half(car + 0x9e, 6100);
    real(car + 0xa0, 8.0f);
    half(car + 0xa8, 3); half(car + 0xaa, 80); half(car + 0xb2, -12);
    half(car + 0xca, 700); real(car + 0xd8, 0.9f); half(car + 0xec, -3072); half(car + 0xf0, 4096);
    assert(!lambo::physics::telemetry(2));

    const auto moving = [](int index) { half(0x80098398u, index); };
    moving(9);
    call(lambo_physics_wheel, 1, bits(0.25f), bits(0.0f));
    call(lambo_physics_wheel, 3, bits(0.5f), bits(2.0f));
    call(lambo_physics_wheel, 4, bits(9.0f), bits(9.0f));       // ignored
    call(lambo_physics_wall, 2, bits(-20.0f), bits(-30.0f));
    moving(10);                             // another car's turn between two ticks of this one
    call(lambo_physics_wheel, 1, bits(0.75f), bits(0.0f));
    call(lambo_physics_wall, 1, bits(-90.0f), bits(1.0f));
    call(lambo_physics_publish, 10);
    moving(-1);
    call(lambo_physics_wheel, 1, bits(0.95f), bits(0.0f));
    moving(9);
    call(lambo_physics_wall, 1, bits(-5.0f), bits(60.0f));      // a softer later step
    const std::vector<uint8_t> before = memory;
    call(lambo_physics_publish, 9);
    assert(memory == before);               // read only

    auto sample = lambo::physics::telemetry(2);
    assert(sample && !lambo::physics::telemetry(1) && !lambo::physics::telemetry(0) && !lambo::physics::telemetry(5));
    assert(sample->update == 1 && sample->speed == 54 && sample->engine_speed == 6100 && sample->gear == 3);
    assert(near(sample->forward_speed, 50) && near(sample->side_speed, 4) && near(sample->vertical_speed, -3));
    assert(near(sample->yaw_rate, 0.02f) && near(sample->throttle, 0.8f) && sample->steering == -12);
    assert(sample->brake == 0);             // demand without the latch does not brake
    assert(sample->wall_corners == 2 && near(sample->wall_impact, 20) && near(sample->wall_slide, 30));
    const auto& wheel = sample->wheel;
    assert(wheel[0].grounded && !wheel[1].grounded && wheel[2].grounded && !wheel[3].grounded);
    assert(wheel[1].surface == 3 && near(wheel[1].roll_rate, 700) && near(wheel[1].slip, 0.25f));
    assert(near(wheel[2].tire_grip, 0.9f) && near(wheel[2].suspension, -0.5f) && near(wheel[0].load, 0.5f));
    assert(near(wheel[3].slip, 0.5f) && near(wheel[3].spin, 2) && wheel[0].slip == 0);

    // The next update starts without the last one's contacts.
    half(car + 0xac, 1);
    call(lambo_physics_publish, 9);
    sample = lambo::physics::telemetry(2);
    assert(sample->update == 2 && sample->wall_corners == 0 && sample->wheel[3].slip == 0 && near(sample->brake, 0.5f));

    // A computer car is for the effects of the port only: no player sample and no mod export. A bad index publishes nothing.
    half(car + 0x0e, 5);
    real(car + 0x14, 1000.0f); real(car + 0x1c, -500.0f);
    real(0x80098478u + 3 * 0x2c, 85.0f); real(0x80098478u + 3 * 0x2c + 8, -130.0f);
    call(lambo_physics_wheel, 3, bits(0.8f), bits(0.0f));
    assert(!lambo::physics::computer_car(5));
    call(lambo_physics_publish, 9);
    const auto rival = lambo::physics::computer_car(5);
    assert(rival && rival->sample.update == 1 && near(rival->sample.wheel[3].slip, 0.8f));
    assert(near(rival->ground[3][0], 1085) && near(rival->ground[3][2], -630));
    for (int channel : {0, 1, 4, 6, 24, 25}) assert(!lambo::physics::computer_car(channel));
    call(lambo_physics_publish, LAMBO_VEHICLE_CAPACITY);
    assert(lambo::physics::telemetry(2)->update == 2);

    // The mod export copies words, and only what the mod asked for.
    lambo::physics::register_telemetry_api();
    const uint32_t out = 0x80300000u;
    constexpr uint32_t size = sizeof(LamboVehicleTelemetry);
    assert(call(get_telemetry, 2, out, size + 64) == int32_t(size) && MEM_W(0, at(out)) == 2);
    assert(static_cast<uint32_t>(MEM_W(offsetof(LamboVehicleTelemetry, brake), at(out))) == bits(0.5f));
    assert(MEM_W(size, at(out)) == 0);
    MEM_W(8, at(out)) = 1234;
    assert(call(get_telemetry, 2, out, 10) == 8 && MEM_W(8, at(out)) == 1234);
    for (uint32_t player : {0u, 1u, 5u, 0xffffffffu}) assert(call(get_telemetry, player, out, size) == 0);
    for (uint32_t bad : {0u, out + 2, 0x7ffffffcu, 0xfffffffcu}) assert(call(get_telemetry, 2, bad, size) == 0);
    assert(call(get_telemetry, 2, out, 0) == 0);

    // A paused game leaves an old sample, which host readers must not see.
    std::this_thread::sleep_for(std::chrono::milliseconds(lambo::physics::kMaximumAgeMs + 30));
    assert(!lambo::physics::telemetry(2));
    call(lambo_physics_publish, 9);         // still a computer car
    lambo_physics_frame(rdram);
    assert(call(get_telemetry, 2, out, size) == int32_t(size));
    half(LAMBO_GUEST_GAME_STATE_ADDR, 6);
    lambo_physics_frame(rdram);
    assert(call(get_telemetry, 2, out, size) == 0 && !lambo::physics::computer_car(5));
    std::cout << "PASS physics telemetry\n";
}
