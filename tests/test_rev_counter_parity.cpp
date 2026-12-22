// USA rev counter parity against its generated ROM oracle.
#include "emitter_stubs.h"
using namespace parity;

PARITY_BODY(func_80056318);

static void text_service(const char* name, uint8_t* rdram, recomp_context* ctx) {
    record(name, rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)});
}

extern "C" {
void func_80076024(uint8_t* rdram, recomp_context* ctx) {
    record("rotate", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
    fill_matrix(rdram, low(ctx->r4));
}
void func_8004DB08(uint8_t* rdram, recomp_context* ctx) {
    record("number", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    for (uint32_t i = 0; i < 4; ++i) byte(rdram, 0x801797e0u + i, static_cast<int>('0' + reply(10) - i));
}
void func_8004D468(uint8_t* rdram, recomp_context* ctx) { text_service("text", rdram, ctx); }
}

static std::vector<uint32_t> dial(uint8_t* rdram, Random& random, unsigned) {
    pattern_tables(rdram);
    word(rdram, 0x800a39cc, 0x80400000u + random.below(64) * 8);
    half(rdram, 0x800986b8, random.between(0, 200));
    half(rdram, 0x80098830, random.between(-9, 9));
    half(rdram, 0x800ce802, random.pick({0, 1, 1, -1}));
    for (uint32_t i = 0; i < 4; ++i)
        half(rdram, 0x80098600 + i * 2, random.pick({0, 0, 1, 24, 39, 40, 41, 231, 232, 240, 255}));
    const float shift = random.range(5000.0f, 9000.0f);
    const float revs = random.chance(30) ? shift - 100.0f : random.range(0.0f, 10000.0f);
    const uint32_t noise = random.next() << 16;     // the callers' upper halves mean nothing
    return {noise | random.below(4), noise | static_cast<uint32_t>(random.between(0, 320)),
            noise | static_cast<uint32_t>(random.between(0, 240)), bits(random.range(0.0f, 400.0f)), bits(revs),
            bits(shift), noise | static_cast<uint32_t>(random.pick({0, 0, 1, 2, 3, 4, 5, 6, 7}))};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80056318, base, 4000, dial, {});
}
