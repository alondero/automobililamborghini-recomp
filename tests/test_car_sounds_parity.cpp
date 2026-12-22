// USA player car tire sound parity against its generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_800256C0);
PARITY_BODY(func_80025834);

extern "C" {
void func_80066F84(uint8_t* rdram, recomp_context* ctx) { sound(rdram, ctx); }
void func_800671F8(uint8_t* rdram, recomp_context* ctx) {
    record("change", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
}
void func_80067328(uint8_t* rdram, recomp_context* ctx) { record("echo", rdram, {low(ctx->r4), low(ctx->r5)}); }
void func_800673A0(uint8_t* rdram, recomp_context* ctx) { record("stop", rdram, {low(ctx->r4)}); }
}

static void car(uint8_t* rdram, Random& random, uint32_t channel) {
    const uint32_t r = racer(channel);
    const int offset = static_cast<int>(channel) - 1;
    for (uint32_t i = 0; i < 2; ++i) {
        half(rdram, r + 0x64 + i * 2, random.pick({-1, -1, -1, 0, 1, 2, 3, 4}));
        floating(rdram, r + 0x68 + i * 4, random.pick({0, 1, 1, 1}) ? random.range(0.0f, 2.0f) : 0.0f);
    }
    for (uint32_t i = 0; i < 4; ++i) half(rdram, r + 0x70 + i * 2, random.pick({-1, -1, -1, 0, 1, 2, 3, 4}));
    if (random.chance(30))
        for (uint32_t offset_of_surface : {0x64u, 0x66u, 0x70u, 0x72u, 0x74u, 0x76u}) half(rdram, r + offset_of_surface, -1);
    // Often a sound this car can select, so both the change and start paths run.
    half(rdram, r + 0x78, random.pick({-1, 66 + offset, 74 + offset, 74 + offset, 28}));
    half(rdram, r + 0x7a, random.between(0, 1));
    half(rdram, r + 0x7c, random.pick({0, 0, 1, 2, 4}));
    half(rdram, r + 0x28, random.between(0, 1));
}

static void race(uint8_t* rdram, Random& random) {
    pattern_tables(rdram);
    for (uint32_t i = 0; i < kVehicleCount; ++i) word(rdram, vehicle(i) + 0x90, static_cast<uint32_t>(random.between(-50, 4000)));
    for (uint32_t i = 0; i < 17; ++i) half(rdram, kBodyMap + i * 2, random.between(0, 63));
    for (uint32_t channel = 1; channel < 5; ++channel) car(rdram, random, channel);
    // An earlier car's surfaces, which the original can compare again.
    half(rdram, 0x800987a0, random.between(-1, 4));
    half(rdram, 0x800987e0, random.between(-1, 4));
}

static std::vector<uint32_t> one_car(uint8_t* rdram, Random& random, unsigned) {
    race(rdram, random);
    half(rdram, 0x800ce6aa, random.between(1, 4));
    return {static_cast<uint32_t>(random.between(0, 63)) | (random.chance(20) ? 0x12340000u : 0u)};
}

static std::vector<uint32_t> players(uint8_t* rdram, Random& random, unsigned) {
    race(rdram, random);
    half(rdram, 0x800ce6a4, random.between(0, 4));
    half(rdram, 0x800ce6aa, random.between(0, 16));
    return {};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_800256C0, base, 500, players, {}) ||
           COMPARE_BODY(func_80025834, base, 8000, one_car, {});
}
