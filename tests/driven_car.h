// One car on a flat plane with one straight wall, driven through the real engine,
// physics, movement and wall bodies of the guest source. Shared by the tests that have
// no oracle: test_physics_rate.cpp, test_ai_pace_modes.cpp and test_native_tick_rate.cpp.
#pragma once
#include "race_core_parity.h"
#include "../guest/physics_options.h"
#include <map>
using namespace parity;

// The harness has no oracle here.
extern "C" {
const unsigned int reference_branches[1] = {};
const int reference_branch_count = 0;
const char* const reference_body_names[1] = {};
const unsigned int reference_body_ranges[1][2] = {};
const int reference_body_count = 0;
void func_8002622C(uint8_t*, recomp_context*);
}

static int failures;
static void expect(bool condition, const std::string& message) {
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; ++failures; }
}
static void expect_close(double value, double original, double share, double slack, const std::string& what) {
    if (std::fabs(value - original) > std::fabs(original) * share + slack)
        expect(false, what + ": " + std::to_string(value) + ", original " + std::to_string(original));
}

static std::map<int, int> options;
static int steps, publications, wall_reports;
static float wall_away;
static std::array<float, 4> slips;
static bool wall_present;
static bool other_cars;             // a test may move more than kCar
static float crest_z = 1e9f;        // from here on the road falls by kDescent
static float wave_height = 0;       // of waves along the road, a kWaveLength for each radian
constexpr float kWaveLength = 600;
static float wave_bank = 0;         // how much such a wave rises from left to right, a unit
constexpr float kDescent = 0.2f;
constexpr float kWallX = 3000.0f;   // the track is where x is smaller
constexpr uint32_t kTriangle = 0x80271000u, kSegments = 0x80272000u;
constexpr uint32_t kCar = 7;

extern "C" {
void lambo_physics_option(uint8_t*, recomp_context* ctx) { ctx->r2 = options[static_cast<int>(ctx->r4)]; }
void lambo_physics_wheel(uint8_t*, recomp_context* ctx) { std::memcpy(&slips.at(low(ctx->r4)), &ctx->r5, 4); }
void lambo_physics_wall(uint8_t*, recomp_context* ctx) {
    ++wall_reports;
    float away;
    std::memcpy(&away, &ctx->r5, 4);
    wall_away = std::min(wall_away, away);
}
void lambo_wall_touch(uint8_t*, recomp_context*) {}
void lambo_physics_publish(uint8_t*, recomp_context* ctx) { expect(low(ctx->r4) == kCar || other_cars, "published car"); ++publications; }

void func_80075720(uint8_t*, recomp_context* ctx) { ctx->f0.fl = std::sqrt(ctx->f12.fl); }
void func_80075730(uint8_t*, recomp_context* ctx) { ctx->f0.fl = std::sin(ctx->f12.fl); }
void func_800758F0(uint8_t*, recomp_context* ctx) { ctx->f0.fl = std::cos(ctx->f12.fl); }
void func_80014100(uint8_t*, recomp_context* ctx) { ++steps; ctx->r2 = 0; }
void func_80014390(uint8_t* rdram, recomp_context*) {
    const float x = get_float(rdram, 0x8009884cu), z = get_float(rdram, 0x800988d8u), beyond = z - crest_z, wave = z / kWaveLength;
    const float slope = (beyond > 0 ? -kDescent : 0.0f) + (wave_height + wave_bank * x) / kWaveLength * std::cos(wave);
    floating(rdram, 0x80098890u, (beyond > 0 ? -kDescent * beyond : 0.0f) + (wave_height + wave_bank * x) * std::sin(wave));
    // The normal of the road.
    floating(rdram, 0x80098ef0u, -wave_bank * std::sin(wave));
    floating(rdram, 0x80098ef8u, 1.0f);
    floating(rdram, 0x80099190u, -slope);
    word(rdram, 0x800ce684u, kTriangle);
    half(rdram, 0x800986a4u, 0);
}
void func_8005A7B0(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = wall_present && get_float(rdram, 0x8009884cu) >= kWallX;
    if (!ctx->r2) return;
    floating(rdram, 0x800988e4u, kWallX);
    floating(rdram, 0x80098cd0u, get_float(rdram, 0x800988d8u));
    floating(rdram, 0x800a2bbcu, 0.0f);
    floating(rdram, 0x800a2bc4u, -1.0f);
}
void func_80010ED4(uint8_t*, recomp_context* ctx) { ctx->f0.fl = 0.0f; }
void func_800139DC(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }
void func_80014D50(uint8_t*, recomp_context*) {}
void func_80025834(uint8_t*, recomp_context*) {}
void func_80066F84(uint8_t*, recomp_context*) {}
void func_800671F8(uint8_t*, recomp_context*) {}
void func_80067328(uint8_t*, recomp_context*) {}
}

struct Input { int throttle = 0; float brake = 0; int steering = 0; };

// One update of the driver's inputs and the whole car.
struct Car {
    std::vector<uint8_t> memory;
    uint8_t* rdram;
    int throttle = 0, steering = 0;
    static constexpr uint32_t v = kVehicles + kCar * kVehicleStride;

    Car(const std::vector<uint8_t>& base, int shift, int channel = 1) : memory(base), rdram(memory.data()) {
        options = {{PHYSICS_STEP_SHIFT, shift}};
        steps = publications = wall_reports = 0;
        wall_away = 0;
        slips = {};
        wall_present = false;
        crest_z = 1e9f;
        half(rdram, 0x800ce6a4u, 1);            // players
        half(rdram, 0x800ce6aau, channel);
        half(rdram, 0x80098398u, kCar);
        half(rdram, 0x800ce6b4u, 2);            // race mode
        word(rdram, 0x800bf1d0u, kSegments);
        half(rdram, kBodyMap + channel * 2, kCar);
        half(rdram, v + 0x0e, channel);
        half(rdram, v + 0x10, 0x38);            // orientation from the sine and cosine pairs
        for (uint32_t cosine : {0x24u, 0x3cu, 0x44u, 0x4cu, 0x60u, 0x68u}) floating(rdram, v + cosine, 1.0f);
        for (uint32_t wheel = 0; wheel < 4; ++wheel) floating(rdram, v + 0xd0 + wheel * 4, 1.0f);
        // The four wheel parts, linked as in the game; the first one holds the last steering angle.
        for (uint32_t part = 0; part < 4; ++part) {
            half(rdram, kParts + part * 0x40 + 0x02, static_cast<int>(part + 1) % 4);
            half(rdram, kParts + part * 0x40 + 0x16, part % 2 ? 270 : 90);
        }
        half(rdram, v + 0x84, 0xff);
        floating(rdram, v + 0x18, 10.0f);
        const uint32_t r = racer(static_cast<uint32_t>(channel));
        floating(rdram, r + 0x4c, 1.0f);
        floating(rdram, r + 0x58, 100.0f);
        run({}, 60);
    }
    void run(Input input, int updates) {
        for (int i = 0; i < updates; ++i) {
            // The game ramps the throttle, and the steering, over several updates.
            steering = std::min(steering + 2, input.steering);
            throttle = std::min(throttle + 10, input.throttle);
            half(rdram, v + 0xaa, throttle);
            floating(rdram, v + 0xa0, input.brake);
            half(rdram, v + 0xac, input.brake > 0);
            half(rdram, v + 0xb2, steering);
            half(rdram, 0x80098694u, steering);     // the driver's own value, which turns the drawn wheels
            recomp_context ctx{};
            ctx.r29 = address(kGuestStack);
            ctx.f_odd = &ctx.f0.u32h;
            func_8002622C(rdram, &ctx);
            for (uint32_t port_word = 0x80901450u; port_word < 0x80901460u; port_word += 4)
                expect(get_word(rdram, port_word) == 0, "a physics setting outlived its car");
        }
    }
    float real(uint32_t offset) { return get_float(rdram, v + offset); }
    int speed() { return get_word(rdram, v + 0x90); }
    float pace() { return std::hypot(real(0x6c), real(0x74)); }
    double drift() {
        return std::fabs(std::remainder(heading() - std::atan2(real(0x6c), real(0x74)), 6.283185307));
    }
    float heading() { return std::atan2(real(0x40), real(0x44)); }
    void push(float vx, float vz) { floating(rdram, v + 0x6c, vx); floating(rdram, v + 0x74, vz); }
};
