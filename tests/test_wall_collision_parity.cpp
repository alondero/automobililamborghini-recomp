// USA wall collision parity against its generated ROM oracle.
#include "race_core_parity.h"
using namespace parity;

extern "C" void func_8005AC84(uint8_t*, recomp_context*);
extern "C" void func_8005AC84_reference(uint8_t*, recomp_context*);

extern "C" void func_80066F84(uint8_t* rdram, recomp_context* ctx) { sound(rdram, ctx); }
extern "C" void func_80075720(uint8_t* rdram, recomp_context* ctx) {
    math("square root", rdram, ctx, [](float v) { return std::sqrt(v); });
}
extern "C" void func_80075730(uint8_t* rdram, recomp_context* ctx) {
    math("sine", rdram, ctx, [](float v) { return std::sin(v); });
}
extern "C" void func_800758F0(uint8_t* rdram, recomp_context* ctx) {
    math("cosine", rdram, ctx, [](float v) { return std::cos(v); });
}
// Telemetry for the host; it reads nothing back and writes no guest memory.
extern "C" void lambo_physics_wall(uint8_t*, recomp_context*) {}
extern "C" void lambo_wall_touch(uint8_t*, recomp_context*) {}
// Car space to world space by the facing pair.
extern "C" void func_80037780(uint8_t* rdram, recomp_context* ctx) {
    record("rotate", rdram, {low(ctx->r4)});
    const uint32_t v = vehicle(low(ctx->r4));
    const float s = get_float(rdram, v + 0x40), c = get_float(rdram, v + 0x44);
    const float x = get_float(rdram, 0x8009884c), z = get_float(rdram, 0x800988d8);
    floating(rdram, 0x8009884c, x * c + z * s);
    floating(rdram, 0x800988d8, z * c - x * s);
}
// The fixture's straight walls. Each one has a point, a direction and the set
// of corners outside it; the first match wins, as with the game's sector walls.
struct Wall { float x, z, along_x, along_z; };
static std::vector<Wall> walls;
// Corners this far inside still count as touching, unless the wall is farther
// from the car's center than the corner can reach.
static float slack;
static float center_x, center_z;
extern "C" void func_8005A7B0(uint8_t* rdram, recomp_context* ctx) {
    record("wall test", rdram, {low(ctx->r4)});
    const float x = get_float(rdram, 0x8009884c), z = get_float(rdram, 0x800988d8);
    ctx->r2 = 0;
    for (const Wall& wall : walls) {
        // Inside is where the along-wall cross product is positive.
        const float inside = (x - wall.x) * wall.along_z - (z - wall.z) * wall.along_x;
        const float center = (center_x - wall.x) * wall.along_z - (center_z - wall.z) * wall.along_x;
        const float arm = std::hypot(x - center_x, z - center_z);
        if (inside > (center < arm * 0.98f ? slack : 0.0f)) continue;
        floating(rdram, 0x800988e4, wall.x);
        floating(rdram, 0x80098cd0, wall.z);
        floating(rdram, 0x800a2bbc, wall.along_x);
        floating(rdram, 0x800a2bc4, wall.along_z);
        ctx->r2 = 1;
        return;
    }
}

static std::vector<uint32_t> configure(uint8_t* rdram, Random& random, unsigned index) {
    const unsigned channel = 1 + index % 16, car = (channel * 5 + index) % 64;
    const uint32_t v = vehicle(car), r = racer(channel);
    pattern_tables(rdram);
    half(rdram, 0x800ce6aa, static_cast<int>(channel));
    half(rdram, 0x800ce6b4, random.between(0, 4));
    half(rdram, 0x800ce79c, random.between(0, 1));
    half(rdram, 0x800ce7a8, random.chance(50));
    half(rdram, 0x800986f8, random.between(0, 3));
    for (unsigned port = 0; port < 4; ++port) {
        half(rdram, 0x800a3a10 + port * 2, random.between(0, 2));
        word(rdram, 0x800a3a30 + port * 4, random.below(30));
        word(rdram, 0x800a3a40 + port * 4, random.below(90));
    }
    const int category = random.between(0, 7);
    // One corner exactly on the wall: small whole positions and a 3-4-5 heading.
    const bool grazing = random.chance(6);
    const float x = grazing ? static_cast<float>(random.between(-500, 500)) : random.range(-40000.0f, 40000.0f);
    const float z = grazing ? static_cast<float>(random.between(-500, 500)) : random.range(-40000.0f, 40000.0f);
    half(rdram, v + 0x0e, static_cast<int>(channel));
    half(rdram, v + 0x12, category);
    floating(rdram, v + 0x14, x);
    floating(rdram, v + 0x1c, z);
    // The wall bearing, and the car's heading measured from it.
    const float bearing = grazing ? 0.0f : random.range(-3.2f, 3.2f);
    static const float quarter = 1.57079633f;
    static const float aims[] = {0.0f, 0.02f, -0.02f, 0.3f, -0.3f, quarter, -quarter, quarter + 0.1f, -quarter - 0.05f, 3.0f};
    const float heading = bearing + (random.chance(60) ? random.pick(aims) : random.range(-3.2f, 3.2f));
    const float s = grazing ? 0.6f : std::sin(heading), c = grazing ? 0.8f : std::cos(heading);
    floating(rdram, v + 0x40, s);
    floating(rdram, v + 0x44, c);
    static const float speeds[] = {0.0f, 0.3f, 1.0f, 4.0f, 9.0f, 12.0f, 60.0f, 200.0f, 400.0f};
    const float speed = random.pick(speeds);
    const float course = random.chance(60) ? heading : random.range(-3.2f, 3.2f);
    floating(rdram, v + 0x6c, std::sin(course) * speed);
    floating(rdram, v + 0x74, std::cos(course) * speed);
    word(rdram, v + 0x90, static_cast<uint32_t>(random.pick({0, 5, 19, 20, 200})));
    half(rdram, v + 0xb2, random.between(-45, 45));
    for (unsigned w = 0; w < 4; ++w) half(rdram, v + 0x86 + w * 2, random.between(0, 7));
    half(rdram, kBodyMap + channel * 2, static_cast<int>(random.chance(85) ? car : (car + 3) % 64));
    half(rdram, vehicle((car + 3) % 64) + 0x0e, 9);
    half(rdram, r + 0x02, random.chance(20));
    half(rdram, r + 0x24, random.between(0, 300));
    half(rdram, r + 0x7e, random.pick({0, 0, 0, 1, 1, 2, 9}));

    // Put the wall between no corner and well past the car's center.
    walls.clear();
    center_x = x;
    center_z = z;
    const float along_x = std::sin(bearing), along_z = std::cos(bearing);
    static const float depths[] = {60.0f, 110.0f, 140.0f, 180.0f, 215.0f, 230.0f, 245.0f, 400.0f};
    const float depth = random.pick(depths) + random.range(-8.0f, 8.0f);
    walls.push_back({x - along_z * depth, z + along_x * depth, along_x, along_z});
    slack = random.chance(80) ? 0.0f : 3.0f;
    if (grazing) {
        float nearest = 0.0f;
        for (uint32_t i = 0; i < 4; ++i) {
            const uint32_t corner = 0x8013e330u + static_cast<uint32_t>(category) * 0x60 + i * 4;
            nearest = std::min(nearest, get_float(rdram, corner) * c + get_float(rdram, corner + 0x10) * s);
        }
        slack = 0.0f;
        walls[0] = {x + nearest, z, 0.0f, 1.0f};
    } else if (random.chance(35)) {
        const float turn = bearing + random.range(0.4f, 2.6f), depth2 = random.range(60.0f, 240.0f);
        const float tx = std::sin(turn), tz = std::cos(turn);
        walls.push_back({x - tz * depth2, z + tx * depth2, tx, tz});
    }
    static const float distances[] = {0.0f, 500.0f, 1200.0f, 2900.0f, 3200.0f, 9000.0f};
    const float distance = random.pick(distances), view = random.range(-3.2f, 3.2f);
    floating(rdram, 0x80900600u + channel * 4, x - std::sin(view) * distance);
    floating(rdram, 0x80900800u + channel * 4, z - std::cos(view) * distance);
    const float look = random.range(-3.2f, 3.2f);
    floating(rdram, 0x80900d00u + channel * 4, std::sin(look));
    floating(rdram, 0x80900c00u + channel * 4, std::cos(look));
    // Left by another car, and read before it is written.
    floating(rdram, 0x800a2bb8, distance == 0.0f ? 0.0f : random.range(-2000.0f, 2000.0f));
    if (distance == 0.0f) floating(rdram, 0x80900800u + channel * 4, z);

    // Routes 0..2 form a loop of three runs of waypoints.
    const int route = random.between(0, 2), waypoint = route * 10 + random.pick({0, 0, 1, 5, 8, 9, 9});
    half(rdram, r + 0x0c, route);
    half(rdram, r + 0x0e, waypoint);
    for (uint32_t i = 0; i < 3; ++i) {
        const uint32_t row = 0x80121750u + i * 0x10;
        half(rdram, row, static_cast<int>(i * 10));
        half(rdram, row + 2, static_cast<int>(i * 10 + 9));
        half(rdram, row + 4, static_cast<int>((i + 2) % 3));
        half(rdram, row + 6, static_cast<int>((i + 1) % 3));
    }
    word(rdram, 0x800bf1c8, 0x80260000u);
    for (uint32_t i = 0; i < 32; ++i) {
        floating(rdram, 0x80260000u + i * 0x10, random.range(-400.0f, 400.0f));
        floating(rdram, 0x80260004u + i * 0x10, random.range(-400.0f, 400.0f));
    }
    return {car | (random.chance(20) ? 0x00070000u : 0)};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return compare("wall collision", func_8005AC84, func_8005AC84_reference, base, 12800, configure,
                   {// Pan is 0..128, so the overflow paths of its unsigned conversion never run.
                    0x8005af84u, 0x8005afb8u, 0x8005afb9u, 0x8005afe1u,
                    0x8005c09cu, 0x8005c0d0u, 0x8005c0d1u, 0x8005c0f9u,
                    // Two or more contacts are certain here, so neither search is empty.
                    0x8005c2a5u, 0x8005c3f5u});
}
