// The brake lamp of a human car with analog pedals on, from the controller to the
// display list. The updater, the lamp effect, the part pool and the scene builder are
// the compiled guest code, and the matrix groups are the port's own; physics and the
// matrix builders are stand-ins. docs/analog-brake.md and docs/interpolation.md.
#include "race_core_parity.h"
#include "rt64_extended_gbi.h"
#include "retail_course.h"
using namespace parity;

// The harness has no oracle here.
extern "C" {
const unsigned int reference_branches[1] = {};
const int reference_branch_count = 0;
const char* const reference_body_names[1] = {};
const unsigned int reference_body_ranges[1][2] = {};
const int reference_body_count = 0;
void func_80019D20(uint8_t*, recomp_context*);
void func_8000A6C0(uint8_t*, recomp_context*);
void lambo_interpolation_object_begin(uint8_t*, uint32_t);
void lambo_interpolation_lamp_begin(uint8_t*, uint32_t);
void lambo_interpolation_object_end(uint8_t*);
}

static int failures;
static void expect(bool condition, const std::string& message) {
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; ++failures; }
}

constexpr int kCar = 7, kWheels = 4, kPartCount = 128;
constexpr uint32_t kPad = 0x800a39e0u, kRace = 0x80902000u + 0x84u;
constexpr uint32_t kDisplayList = 0x80300000u, kModel = 0x80210000u, kHeader = 0x80200000u, kLights = 0x80201000u;
constexpr int kBrakeButton = 0x4000;
constexpr float kFullBrakes = 16.0f;

static float pedal;

extern "C" {
void lambo_vehicle_input(uint8_t*, recomp_context* ctx) {
    const uint32_t kind = low(ctx->r5);
    uint32_t sample = 0;
    if (kind < 2) sample = 0x80000000u | (kind == 1 ? static_cast<uint32_t>(std::lround(pedal * 65535.0f)) : 0u);
    ctx->r2 = address(sample);
}
void lambo_vehicle_observe(uint8_t*, recomp_context*) {}
void func_80014D50(uint8_t*, recomp_context*) {}
void func_80025834(uint8_t*, recomp_context*) {}
void func_8002622C(uint8_t*, recomp_context*) {}
void func_80028250(uint8_t*, recomp_context*) {}
void func_8002D37C(uint8_t*, recomp_context*) {}
void func_80037BC0(uint8_t*, recomp_context*) {}
void func_80045BDC(uint8_t*, recomp_context*) {}
void func_80075278(uint8_t*, recomp_context*) {}
void func_80076024(uint8_t*, recomp_context*) {}
void func_80075720(uint8_t*, recomp_context* ctx) { ctx->f0.fl = std::sqrt(ctx->f12.fl); }
void func_80075730(uint8_t*, recomp_context* ctx) { ctx->f0.fl = std::sin(ctx->f12.fl); }
void func_800758F0(uint8_t*, recomp_context* ctx) { ctx->f0.fl = std::cos(ctx->f12.fl); }

void lambo_scene_begin(uint8_t*, recomp_context*) {}
void lambo_scene_end(uint8_t*, recomp_context*) {}
void lambo_scene_object_begin(uint8_t* rdram, recomp_context* ctx) {
    lambo_interpolation_object_begin(rdram, low(ctx->r4) & 0xffffu);
}
void lambo_scene_lamp_begin(uint8_t* rdram, recomp_context* ctx) {
    lambo_interpolation_lamp_begin(rdram, low(ctx->r4) & 0xffffu);
}
void lambo_scene_object_end(uint8_t* rdram, recomp_context*) { lambo_interpolation_object_end(rdram); }
void lambo_scene_object_distance(uint8_t*, recomp_context* ctx) { ctx->r2 = ctx->r4; }
void lambo_scene_radius(uint8_t*, recomp_context* ctx) { ctx->f0.fl = ctx->f12.fl; }
void lambo_scene_cone(uint8_t*, recomp_context* ctx) { ctx->f0.d = ctx->f12.d; }
void lambo_race_camera_orbit(uint8_t*, recomp_context* ctx) { ctx->f0.fl = 0.0f; }
void lambo_scene_road(uint8_t*, recomp_context*) {}
void lambo_scene_scenery(uint8_t*, recomp_context* ctx) { ctx->r2 = ctx->r4; }
void lambo_scene_row_entry(uint8_t*, recomp_context* ctx) { ctx->r2 = ctx->r4; }
void lambo_scene_row_more(uint8_t*, recomp_context* ctx) { ctx->r2 = ctx->r4; }
void lambo_scene_row_residual(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }
void lambo_scene_near_row(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }
void lambo_scene_drawn_slot(uint8_t*, recomp_context* ctx) { ctx->r2 = ctx->r4; }
void lambo_scene_spray(uint8_t*, recomp_context*) {}
}

// Matrices loaded in each matrix group, by group ID, as RT64 would file them.
using Groups = std::map<uint32_t, std::vector<uint32_t>>;

struct Race {
    std::vector<uint8_t> memory;
    uint8_t* rdram;
    static constexpr uint32_t car = kVehicles + kCar * kVehicleStride;

    explicit Race(const std::vector<uint8_t>& base) : memory(base), rdram(memory.data()) {
        half(rdram, 0x800ce6a4u, 1);    // players
        half(rdram, 0x800ce6a6u, 1);    // viewport
        half(rdram, 0x800ce6b0u, 3);    // racing
        half(rdram, 0x800ce6b4u, 2);    // race mode
        half(rdram, car, 0x09);         // a car, with a model for each distance
        half(rdram, car + 0x06, -1);
        half(rdram, car + 0x0e, 1);
        half(rdram, car + 0x58, -1);
        half(rdram, car + 0x5a, -1);
        word(rdram, car + 0x08, kModel);
        floating(rdram, car + 0x68, 1.0f);
        floating(rdram, car + 0xbc, 1.0f);
        half(rdram, kBodyMap + 2, kCar);
        half(rdram, kRace + 0x44, 100);
        // Wheels in parts 0 to 3, and the rest free, as the pool links them.
        for (int i = 0; i < kPartCount; ++i) {
            const uint32_t part = kParts + static_cast<uint32_t>(i) * 0x40;
            half(rdram, part, i < kWheels ? kCar : -1);
            half(rdram, part + 0x02, i < kWheels - 1 ? i + 1 : -1);
            half(rdram, part + 0x04, i < kWheels ? i + 1 < kWheels ? i + 1 : -1 : i - 1);
            half(rdram, part + 0x06, i < kWheels ? i - 1 : i + 1 < kPartCount ? i + 1 : -1);
            half(rdram, part + 0x0c, 0x0f);
            word(rdram, part + 0x08, kModel);
        }
        half(rdram, 0x800a672cu, kWheels - 1);
        half(rdram, 0x800a672eu, kWheels);
        half(rdram, 0x800a6730u, kPartCount - kWheels);
        // What the scene builder reads for one car in front of the camera.
        word(rdram, 0x80098238u, kHeader);
        for (uint32_t i = 0; i < 8; ++i) word(rdram, kHeader + 0x1d4 + i * 0x1c, kLights + i * 0x28);
        for (uint32_t i = 0; i < 8; ++i) half(rdram, kModel + i * 2, 1000 * static_cast<int>(i + 1));
        for (uint32_t view = 0; view < 5; ++view) {
            half(rdram, 0x80900100u + view * 2, 500);
            floating(rdram, 0x80900800u + view * 4, -900.0f);
            floating(rdram, 0x80900c00u + view * 4, 1.0f);
        }
    }
    void call(Body body, uint32_t argument) {
        recomp_context ctx{};
        ctx.r29 = address(kGuestStack);
        ctx.f_odd = &ctx.f0.u32h;
        ctx.r4 = address(argument);
        body(rdram, &ctx);
    }
    void run(int buttons, float pressed, int updates) {
        for (int i = 0; i < updates; ++i) {
            half(rdram, kPad, buttons);
            pedal = pressed;
            call(func_80019D20, kCar);
        }
    }
    int extra_parts() {
        int count = 0;
        for (int i = get_half(rdram, car + 2); i >= 0 && count <= kPartCount; ++count)
            i = get_half(rdram, kParts + static_cast<uint32_t>(i) * 0x40 + 2);
        return count - kWheels;
    }
    int free_parts() { return get_half(rdram, 0x800a6730u); }
    int lamp_opacity() {
        int i = get_half(rdram, car + 2);
        for (int wheel = 0; wheel < kWheels && i >= 0; ++wheel) i = get_half(rdram, kParts + static_cast<uint32_t>(i) * 0x40 + 2);
        return i < 0 ? 0 : MEM_BU(0, address(kParts + static_cast<uint32_t>(i) * 0x40 + 0x23));
    }
    float demand() { return get_float(rdram, car + 0xa0); }
    // The physics brakes while the latch is above zero.
    bool braking() { return get_half(rdram, car + 0xac) > 0 && demand() > 0.0f; }

    Groups draw() {
        word(rdram, 0x800a39ccu, kDisplayList);
        call(func_8000A6C0, kCar);
        Groups groups;
        std::vector<uint32_t> stack{0};
        const uint32_t end = static_cast<uint32_t>(get_word(rdram, 0x800a39ccu));
        for (uint32_t at = kDisplayList; at < end; at += 8) {
            const uint32_t command = static_cast<uint32_t>(get_word(rdram, at));
            if (command == (0x64000000u | G_EX_MATRIXGROUP_V1)) {
                stack.push_back(static_cast<uint32_t>(get_word(rdram, at + 4)));
                expect((get_word(rdram, at + 8) & 1) != 0, "a matrix group replaced the one around it");
                at += 8;
            } else if (command == (0x64000000u | G_EX_POPMATRIXGROUP_V1)) {
                stack.pop_back();
            } else if (command >> 24 == 0x01u) {
                groups[stack.back()].push_back(command);
            }
            if (stack.empty()) { expect(false, "a matrix group ended twice"); return groups; }
        }
        expect(stack.size() == 1, "a matrix group was left open");
        return groups;
    }
};

static void lamp_follows(const std::vector<uint8_t>& base, const std::string& how, int buttons, float pressed) {
    Race race(base);
    const int free = race.free_parts();
    race.run(0, 0, 3);
    expect(race.extra_parts() == 0, how + ": a lamp before braking");
    for (int press = 1; press <= 3; ++press) {
        const std::string when = how + ", press " + std::to_string(press) + ": ";
        race.run(buttons, pressed, 1);
        expect(race.braking(), when + "the car does not brake");
        expect(race.extra_parts() == 1, when + std::to_string(race.extra_parts()) + " lamps while braking");
        race.run(buttons, pressed, 20);
        expect(race.braking(), when + "the car stopped braking");
        expect(race.extra_parts() == 1, when + std::to_string(race.extra_parts()) + " lamps after a while");
        expect(race.lamp_opacity() == 255, when + "lamp opacity " + std::to_string(race.lamp_opacity()));
        race.run(0, 0, 1);
        expect(!race.braking(), when + "the car still brakes");
        race.run(0, 0, 9);
        expect(race.extra_parts() == 0, when + std::to_string(race.extra_parts()) + " lamps left on after release");
        expect(race.free_parts() == free, when + "parts leaked");
    }
}

// The force must not drop and build up again while the driver keeps braking.
static void change_of_control(const std::vector<uint8_t>& base) {
    Race race(base);
    race.run(0, 1.0f, 20);
    expect(race.demand() == kFullBrakes, "full pedal is full brakes");
    for (int change = 0; change < 6; ++change) {
        const bool button = change % 2 == 0;
        for (int update = 0; update < 20; ++update) {
            race.run(button ? kBrakeButton : 0, 1.0f, 1);
            const bool steady = race.demand() == kFullBrakes && race.extra_parts() == 1 && race.lamp_opacity() == 255;
            expect(steady, std::string(button ? "pedal to button" : "button to pedal") + ", update " + std::to_string(update + 1) +
                               ": brakes at " + std::to_string(race.demand()) + ", " + std::to_string(race.extra_parts()) + " lamps");
            if (!steady) break;
        }
    }
    race.run(0, 0, 10);
    expect(race.extra_parts() == 0, "a lamp left on after changing controls");
}

static void pedal_force(const std::vector<uint8_t>& base) {
    Race race(base);
    for (int update = 1; update <= 12; ++update) {
        race.run(0, 0.5f, 1);
        expect(std::fabs(race.demand() - std::min(static_cast<float>(update), 8.0f)) < 0.001f, "half a pedal builds up one unit an update to half force");
    }
    race.run(0, 0.25f, 1);
    expect(std::fabs(race.demand() - 4.0f) < 0.001f, "easing the pedal eases the brakes at once");
    race.run(0, 0, 1);
    expect(race.demand() == 0.0f, "no pedal, no force");
}

// Out of time, the game brakes the car itself. A pedal at rest must not stop that.
static void out_of_time(const std::vector<uint8_t>& base) {
    Race race(base);
    half(race.rdram, kRace + 0x02, 2);
    race.run(0, 0, 40);
    expect(race.demand() == kFullBrakes, "the game's own braking at " + std::to_string(race.demand()));
    expect(race.extra_parts() == 1, std::to_string(race.extra_parts()) + " lamps on a car that is out of time");
}

// RT64 leaves a car without its last frame when the matrices in its group change in
// number. The car then jumps against the camera, which looks like a camera jolt.
static void lamp_keeps_the_car_matched(const std::vector<uint8_t>& base) {
    Race race(base);
    race.run(0, 0, 1);
    const Groups dark = race.draw();
    expect(dark.size() == 1 && dark.begin()->second.size() >= 1 + kWheels, "the car draws a body and wheels in one group");
    if (dark.empty()) return;
    const uint32_t id = dark.begin()->first;
    race.run(kBrakeButton, 0, 2);
    const Groups lit = race.draw();
    expect(lit.count(id) && lit.at(id) == dark.at(id), "the brake lamp changed the matrices in the car's group");
    size_t before = 0, after = 0;
    for (const auto& group : dark) before += group.second.size();
    for (const auto& group : lit) after += group.second.size();
    expect(after > before, "the brake lamp is not drawn");
    race.run(kBrakeButton, 0, 1);
    const Groups next = race.draw();
    expect(next == lit, "the lamp's own group changed between frames");
    size_t reflecting = 0;
    for (const auto& group : lit) reflecting += (group.first & 0x80000u) != 0;
    expect(reflecting == lit.size() - 1, "every group of the car but the lamp reflects");
    for (const auto& group : lit)
        expect((group.first & 0xfff0ffffu) == (0x10000000u | kCar), "RT shadows cannot tell which car the lamp belongs to");
    race.run(0, 0, 10);
    expect(race.draw() == dark, "the car's group did not return to normal");
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    lamp_follows(base, "button", kBrakeButton, 0);
    lamp_follows(base, "pedal", 0, 1.0f);
    lamp_follows(base, "button and pedal", kBrakeButton, 1.0f);
    change_of_control(base);
    pedal_force(base);
    out_of_time(base);
    lamp_keeps_the_car_matched(base);
    if (failures) return 1;
    std::cout << "PASS brake lamp with analog pedals\n";
}
