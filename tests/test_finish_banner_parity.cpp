// USA finish banner parity against its generated ROM oracle.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_80059C2C);

extern "C" {
void func_8004C070(uint8_t* rdram, recomp_context* ctx) {
    record("large text", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
}
void func_8004D468(uint8_t* rdram, recomp_context* ctx) {
    record("small text", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)});
}
void func_8005464C(uint8_t* rdram, recomp_context* ctx) {
    record("time", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    word(rdram, 0x801797e0, reply(0xffffffffu));
}
}

static std::vector<uint32_t> frame(uint8_t* rdram, Random& random, unsigned) {
    pattern_tables(rdram);
    const uint32_t player = random.below(2);
    // Every step of both animations, and the stay that follows.
    const int phase = random.pick({0, 0, 1, 1, 2, 3, -1});
    half(rdram, 0x80098718 + player * 2, phase);
    half(rdram, 0x80098728 + player * 2, phase == 0 ? random.between(0, 29) : random.between(0, 9) * 2);
    half(rdram, racer(player + 1) + 6, random.between(1, 6));
    word(rdram, 0x800a39cc, 0x80400000u + random.below(64) * 8);
    for (uint32_t table : {0x80098cb0u, 0x800987f8u})
        for (uint32_t i = 0; i < 8; ++i) half(rdram, table + i * 2, random.between(0, 59));
    // The words are loaded with the menu data.
    for (uint32_t i = 0; i < 64; ++i) word(rdram, 0x8013e6bc + i * 4, 0x80167000u + i * 12);
    const float scale = random.pick({0, 1, 2}) == 0 ? 0.75f : random.range(0.5f, 1.2f);
    uint32_t bits;
    std::memcpy(&bits, &scale, 4);
    const auto noisy = [&](int value) { return (random.next() << 16) | (static_cast<uint32_t>(value) & 0xffff); };
    return {noisy(static_cast<int>(player)), noisy(random.between(0, 1)), bits,
            noisy(random.between(-20, 320)), noisy(random.between(-20, 240))};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80059C2C, base, 8000, frame, {});
}
