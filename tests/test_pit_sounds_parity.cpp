// USA pit sound and unused pit camera parity against their generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_8006ABD8);
PARITY_BODY(func_8006AE7C);
PARITY_BODY(func_8006B320);

extern "C" {
void func_80066F84(uint8_t* rdram, recomp_context* ctx) { sound(rdram, ctx); }
void func_800671F8(uint8_t* rdram, recomp_context* ctx) {
    record("change sound", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
}
void func_80075730(uint8_t* rdram, recomp_context* ctx) { math("sine", rdram, ctx, std::sin); }
void func_800758F0(uint8_t* rdram, recomp_context* ctx) { math("cosine", rdram, ctx, std::cos); }
}

static std::vector<uint32_t> path(uint8_t* rdram, Random& random, unsigned) {
    const uint32_t player = random.below(2);
    // Times only rise. In most paths one key has the time that waits for the player.
    int step[12], time = random.chance(60) ? 222 : 220;
    const int hold = random.between(0, 10);
    for (int& s : step) s = random.pick({1, 2, 6, 6, 6, 40});
    for (int i = 0; i < hold; ++i) time -= step[i];
    for (int i = 0; i < 12; ++i) {
        for (uint32_t at = 4; at < 0x20; at += 4) floating(rdram, 0x8020f698u + static_cast<uint32_t>(i) * 32 + at, random.range(-400, 400));
        word(rdram, 0x8020f698u + static_cast<uint32_t>(i) * 32, static_cast<uint32_t>(time));
        time += step[i];
    }
    for (uint32_t i = 0; i < 2; ++i) {
        const int key = random.chance(30) ? hold : random.between(0, 10);
        const int duration = get_word(rdram, 0x8020f6b8u + static_cast<uint32_t>(key) * 32) -
                             get_word(rdram, 0x8020f698u + static_cast<uint32_t>(key) * 32);
        word(rdram, 0x8008c340u + i * 4, static_cast<uint32_t>(key));
        word(rdram, 0x8008c348u + i * 4, static_cast<uint32_t>(random.chance(50) ? duration - random.between(0, 2) : random.between(-1, 40)));
        word(rdram, 0x8008c350u + i * 4, static_cast<uint32_t>(random.between(1, 11)));
        byte(rdram, 0x8020fbdcu + i, random.pick({0, 0, 1, 255}));
    }
    return {player};
}

static std::vector<uint32_t> engine(uint8_t* rdram, Random& random, unsigned) {
    const uint32_t player = random.below(2);
    static const float near_limits[] = {0.5f, 0.499f, 0.505f, 0.51f, 0.53f, 0.6f, 0.71f, 0.7125f, 0.8125f, 0.9f, 1.29f, 1.3f, 1.2999999f, 1.31f};
    for (uint32_t i = 0; i < 2; ++i) byte(rdram, 0x8020fbd4u + i, random.pick({0, 3, 4, 5, 255}));
    word(rdram, 0x800a2d00, random.next() << 9 | static_cast<uint32_t>(random.pick({0, 287, 288, 296, 304, 305, 511, random.between(0, 511)})));
    word(rdram, 0x80229c84, static_cast<uint32_t>(random.pick({0, 29, 30, 31, 32, 124, 125, 126, 127, -1, random.between(0, 130)})));
    word(rdram, 0x801e9eb0, static_cast<uint32_t>(random.pick({0, 1, 1, 1, 1, 2, 2, 3, 4, 4, 5, -1})));
    // The gear is unsigned: its conversion has a branch for the high half.
    word(rdram, 0x801e9eb4, static_cast<uint32_t>(random.pick({1, 2, 3, 4, 5, 5, 0, -2, -1000000, 0x7fffffff, -1})));
    word(rdram, 0x80229c88, static_cast<uint32_t>(random.between(-1, 90)));
    const float pitch = random.chance(60) ? random.pick(near_limits) : random.range(0.3f, 1.5f);
    floating(rdram, 0x80229c8c, pitch);
    floating(rdram, 0x80229c90, random.chance(20) ? pitch : random.chance(20) ? 0.5f : random.range(0.3f, 1.5f));
    floating(rdram, 0x80229c94, random.chance(20) ? 0.0f : random.range(0.0f, 0.1f));
    floating(rdram, 0x80229c98, random.chance(20) ? pitch : random.range(0.5f, 1.3f));
    return {player | (random.chance(20) ? random.next() & 0xffffff00u : 0)};
}

static std::vector<uint32_t> mistake(uint8_t* rdram, Random& random, unsigned) {
    // The counters start at 0; -1 would leave the sound number unchanged.
    for (uint32_t i = 0; i < 2; ++i) word(rdram, 0x8020fbb8u + i * 4, static_cast<uint32_t>(random.pick({0, 1, 2, 3, 4, 5, 6, 7, -1})));
    word(rdram, 0x80229c80, static_cast<uint32_t>(random.pick({0, 25, 80})));
    return {random.below(2) | (random.chance(20) ? random.next() & 0xffffff00u : 0)};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_8006ABD8, base, 4000, path, {}) |
           // The gear was set to 1 just before this conversion.
           COMPARE_BODY(func_8006AE7C, base, 12000, engine, {0x8006a514}) |
           COMPARE_BODY(func_8006B320, base, 1000, mistake, {});
}
