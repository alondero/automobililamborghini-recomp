// USA vehicle movement and ground contact parity against its generated ROM oracle.
#include "race_core_parity.h"
using namespace parity;

extern "C" void func_800170C4(uint8_t*, recomp_context*);
extern "C" void func_800170C4_reference(uint8_t*, recomp_context*);

extern "C" void func_80075720(uint8_t* rdram, recomp_context* ctx) {
    math("square root", rdram, ctx, [](float v) { return std::sqrt(v); });
}

// Fixture data for the stand-ins: body slopes, the ground plane, one bump for
// each wheel, and ground triangles.
constexpr uint32_t kFixture = 0x80270000u, kTriangles = 0x80271000u, kMaterials = 0x80272000u;

extern "C" void func_8005AC84(uint8_t* rdram, recomp_context* ctx) {
    record("walls", rdram, {low(ctx->r4)});
    const uint32_t v = vehicle(low(ctx->r4));
    if (reply(4) == 0) floating(rdram, v + 0x14, get_float(rdram, v + 0x14) + 3.5f);
}
// Turns the wheel center from body to world axes.
extern "C" void func_80037780(uint8_t* rdram, recomp_context* ctx) {
    record("body to world", rdram, {low(ctx->r4)});
    const float x = get_float(rdram, 0x8009884c), z = get_float(rdram, 0x800988d8);
    const float s = get_float(rdram, kFixture), c = get_float(rdram, kFixture + 4);
    floating(rdram, 0x8009884c, x * c + z * s);
    floating(rdram, 0x80098890, x * get_float(rdram, kFixture + 8) + z * get_float(rdram, kFixture + 12));
    floating(rdram, 0x800988d8, z * c - x * s);
}
extern "C" void func_80014390(uint8_t* rdram, recomp_context*) {
    record("ground height", rdram, {});
    const uint32_t wheel = static_cast<uint32_t>(get_half(rdram, 0x800986a8));
    floating(rdram, 0x80098890,
             get_float(rdram, 0x8009884c) * get_float(rdram, kFixture + 16) +
             get_float(rdram, 0x800988d8) * get_float(rdram, kFixture + 20) +
             get_float(rdram, kFixture + 24) + get_float(rdram, kFixture + 32 + wheel * 4));
    const uint32_t triangle = reply(8);
    word(rdram, 0x800ce684, kTriangles + triangle * 0x20);
    half(rdram, 0x800986a4, static_cast<int>(triangle + 3));
}

static std::vector<uint32_t> configure(uint8_t* rdram, Random& random, unsigned index) {
    const uint32_t car = random.below(kVehicleCount), v = vehicle(car);
    pattern_tables(rdram);
    const unsigned channel = random.chance(60) ? 1 + random.below(4) : 5 + random.below(12);
    half(rdram, 0x80098398, static_cast<int>(car));
    half(rdram, 0x800ce6aa, static_cast<int>(channel));
    half(rdram, v + 0x0e, static_cast<int>(channel));
    half(rdram, v + 0x12, random.between(0, 5));
    for (uint32_t i = 0; i < 0x100; i += 4) word(rdram, 0x800982c0u + i, 0x42000000u + i * 11);
    for (uint32_t i = 0; i < 8; ++i) {
        half(rdram, kTriangles + i * 0x20 + 12, random.between(0, 7));
        half(rdram, kTriangles + i * 0x20 + 14, random.between(0, 9));
    }
    word(rdram, 0x800bf1d0, kMaterials);
    for (uint32_t i = 0; i < 0x300; i += 2) half(rdram, kMaterials + i, static_cast<int>(i * 3 + 1));

    // Flat, sloped, or around 2^20, where float precision changes and sums round.
    const int kind = random.pick({0, 1, 1, 1, 2});
    const float heading = random.range(-3.1f, 3.1f);
    const float slope = kind == 1 ? 0.25f : 0.0f;
    floating(rdram, kFixture, std::sin(heading));
    floating(rdram, kFixture + 4, std::cos(heading));
    floating(rdram, kFixture + 8, random.range(-slope, slope));
    floating(rdram, kFixture + 12, random.range(-slope, slope));
    floating(rdram, kFixture + 16, random.range(-slope, slope));
    floating(rdram, kFixture + 20, random.range(-slope, slope));
    const float level = kind == 2 ? random.range(1048566.0f, 1048586.0f) : 0.0f;
    floating(rdram, kFixture + 24, level);
    const float bump = kind == 2 ? 20.0f : random.pick({0, 1, 6, 30});
    for (uint32_t i = 0; i < 4; ++i) floating(rdram, kFixture + 32 + i * 4, random.range(-bump, bump));
    // Four grounds almost in one plane: only rounding decides which wheel is out.
    if (kind == 2 && random.chance(70))
        floating(rdram, kFixture + 44, get_float(rdram, kFixture + 32) + get_float(rdram, kFixture + 40) -
                                           get_float(rdram, kFixture + 36) + random.between(-2, 2) * 0.0625f);
    const float place = kind == 0 ? 0.0f : random.range(-4000.0f, 4000.0f);
    floating(rdram, v + 0x14, place);
    floating(rdram, v + 0x18, level + place * slope * 0.3f + (kind == 2 ? -60 : random.pick({-30, 0, 5, 9, 12, 30, 400})) +
                                  random.range(-4.0f, 4.0f));
    floating(rdram, v + 0x1c, -place);
    floating(rdram, v + 0x6c, random.range(-60, 60));
    floating(rdram, v + 0x70, random.pick({0, 0, -4, -60, -149, -300, 40, 300}) + random.range(-1, 1));
    floating(rdram, v + 0x74, random.range(-60, 60));
    floating(rdram, v + 0xe4, kind == 2 ? 0.0f : random.pick({0, 0, -30, -41, -60, -200}));
    for (uint32_t i = 0; i < 4; ++i)
        half(rdram, v + 0xe8 + i * 2, kind == 2 ? 0 : random.pick({0, 0, 2000, 5000, -6144, -9000, -20000, 6144}));
    half(rdram, v + 0x84, random.between(0, 255));

    // Unit normal and turn axis; some lean on one axis only or not at all.
    const int lean = random.between(0, 12);
    float nx = lean < 6 ? random.range(-0.5f, 0.5f) : lean == 6 ? 0.3f : 0.0f;
    float nz = lean < 6 ? random.range(-0.5f, 0.5f) : lean == 7 ? -0.3f : 0.0f;
    float ny = random.chance(12) ? 0.5f : 1.0f;
    if (lean == 9) nx = ny = nz = 0.0f;  // an unfilled record
    // On its side about one axis; the turn is then refused.
    if (lean == 10) nx = 1.0f, ny = 0.0f;
    if (lean == 11) nx = 0.9f, ny = 0.3f;
    if (lean == 12) nz = 0.9f, ny = 0.3f;
    const float length = lean == 9 ? 1.0f : std::sqrt(nx * nx + ny * ny + nz * nz);
    floating(rdram, v + 0x20, nx / length);
    floating(rdram, v + 0x24, ny / length);
    floating(rdram, v + 0x28, nz / length);
    const float around = random.range(-3.1f, 3.1f);
    floating(rdram, v + 0x2c, std::cos(around));
    floating(rdram, v + 0x30, lean == 9 ? 1.0f : 0.0f);
    floating(rdram, v + 0x34, std::sin(around));
    const float turn = random.range(0.001f, 0.035f);
    const bool turning = lean != 9 && random.chance(65);
    floating(rdram, v + 0x5c, turning ? std::sin(turn) : 0.0f);
    floating(rdram, v + 0x60, turning ? std::cos(turn) : 1.0f);
    return {car | (index % 5 == 0 ? 0x00030000u : 0u)};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return compare("vehicle motion", func_800170C4, func_800170C4_reference, base, 16000, configure,
                   // Explained in docs/vehicle-motion-source.md.
                   {0x80016c64u + 1u, 0x800170a4u, 0x800172fcu, 0x80017400u + 1u, 0x80017f5cu + 1u, 0x80018008u,
                    0x80018008u + 1u});
}
