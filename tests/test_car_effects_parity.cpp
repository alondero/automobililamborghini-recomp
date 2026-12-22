// USA brake part and car shadow parity against generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_80029DCC);
PARITY_BODY(func_8002A070);
PARITY_BODY(func_8002807C);
PARITY_BODY(func_80014D50);

// The port's larger-field rule for the oracle; the guest reads the flag itself.
extern "C" int lambo_field_car(uint8_t* rdram, int object) {
    return object >= 0 && object < 64 && (get_half(rdram, vehicle(static_cast<uint32_t>(object))) & 8);
}
extern "C" {
void func_80012E7C(uint8_t* rdram, recomp_context* ctx) {
    std::vector<uint32_t> arguments = {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)};
    for (int offset = 0x10; offset < 0x44; offset += 4) arguments.push_back(stacked(rdram, ctx, offset));
    record("add part", rdram, arguments);
    ctx->r2 = 0;
}
void func_800131A8(uint8_t* rdram, recomp_context* ctx) { record("free part", rdram, {low(ctx->r4)}); }
void func_80037780(uint8_t* rdram, recomp_context* ctx) {
    record("turn", rdram, {low(ctx->r4)});
    floating(rdram, 0x8009884c, get_float(rdram, 0x8009884c) * 0.6f + 3.0f);
    floating(rdram, 0x800988d8, get_float(rdram, 0x800988d8) * 0.8f - 5.0f);
}
void func_80014390(uint8_t* rdram, recomp_context*) {
    record("ground", rdram, {});
    floating(rdram, 0x80098890, static_cast<float>(reply(6000)) - 3000.0f);
}
}

static std::vector<uint32_t> cars(uint8_t* rdram, Random& random, unsigned) {
    pattern_tables(rdram);
    const int now = random.between(0, 63);
    half(rdram, 0x80098398, now);
    for (int i = 0; i < 64; ++i) {
        const uint32_t v = vehicle(static_cast<uint32_t>(i));
        half(rdram, v, static_cast<int>(random.next() & 0xffff));
        half(rdram, v + 2, random.chance(15) ? 110 : random.between(0, 60));
        half(rdram, v + 0x0c, random.between(0, 31));
        half(rdram, v + 0x0e, random.pick({-1, 0, 1, 4, 5, 8, 12, 13, 14, 16, 20}));
        half(rdram, v + 0x12, random.between(0, 7));
        half(rdram, v + 0x5a, random.between(0, 63));
        half(rdram, v + 0xac, random.pick({0, 0, 1, 2, -32768, -32767}));
        floating(rdram, v + 0x14, random.range(-9000, 9000));
        floating(rdram, v + 0x18, random.range(-900, 900));
        floating(rdram, v + 0x1c, random.range(-9000, 9000));
        // A list that ends: each object links to a lower number.
        half(rdram, v + 6, i - random.between(1, 9) < 0 ? -1 : i - 1 - static_cast<int>(random.below(static_cast<unsigned>(i))) % 9);
    }
    half(rdram, 0x800a5ee0, random.chance(3) ? -1 : random.between(0, 63));
    for (int i = 0; i < 128; ++i) {
        const uint32_t p = kParts + static_cast<uint32_t>(i) * 0x40;
        half(rdram, p + 2, i > 100 || (i > 70 && random.chance(40)) ? -1 : i + random.between(1, 8));
        byte(rdram, p + 0x23, random.pick({0, 63, 64, 127, 128, 191, 254, 255}));
    }
    half(rdram, 0x8008c184, random.between(0, 1));
    word(rdram, 0x800b9814, 0x8013d2d8u);
    for (uint32_t a = 0x800a2fa8u; a < 0x800a2fb8u; a += 4) floating(rdram, a, random.range(-1.5f, 1.5f));
    return {(random.next() & 0xffff0000u) | static_cast<uint32_t>(now),
            (random.next() & 0xffff0000u) | static_cast<uint32_t>(random.between(0, 31))};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80029DCC, base, 4000, cars, {}) ||
           COMPARE_BODY(func_8002A070, base, 4000, cars, {}) ||
           COMPARE_BODY(func_8002807C, base, 600, cars, {}) ||
           COMPARE_BODY(func_80014D50, base, 1500, cars, {});
}
