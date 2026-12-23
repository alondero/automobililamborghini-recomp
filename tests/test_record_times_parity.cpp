// USA race time, best-five and results panel parity against the generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_80040868);
PARITY_BODY(func_80041C14);
PARITY_BODY(func_80041E04);
PARITY_BODY(func_8005464C);
PARITY_BODY(func_8005482C);
PARITY_BODY(func_80054BCC);

extern "C" {
void func_8004D468(uint8_t* rdram, recomp_context* ctx) {
    record("text", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)});
}
void func_8004DB08(uint8_t* rdram, recomp_context* ctx) {
    record("number", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    word(rdram, 0x801797e0u, reply(0xffffffffu));
}
}

static uint32_t narrow(Random& random, int value) {
    return random.chance(25) ? (random.next() & 0xffff0000u) | (static_cast<uint32_t>(value) & 0xffffu)
                             : static_cast<uint32_t>(value);
}

static void race_time(uint8_t* rdram, uint32_t a, Random& random, int hours, int minutes) {
    half(rdram, a, hours);
    half(rdram, a + 2, minutes);
    half(rdram, a + 4, random.between(0, 59));
    half(rdram, a + 6, random.between(0, 59));
}

static std::vector<uint32_t> best_five(uint8_t* rdram, Random& random, unsigned) {
    half(rdram, 0x800ce79cu, random.pick({0, 0, 1, 1, 2, -1}));
    half(rdram, 0x800ce794u, random.pick({0, 1, 2, 3, 4, 5, 5, 5, 5, 6, -1}));
    for (uint32_t a = 0x800a4160u; a < 0x800a4870u; a += 4) word(rdram, a, random.next());
    for (uint32_t table = 0; table < 6; ++table)
        for (uint32_t place = 0; place < 5; ++place)
            race_time(rdram, 0x800a4382u + table * 0x6e + place * 8, random, random.between(-9, 9),
                      random.between(0, 2) + static_cast<int>(place));
    const uint32_t player = random.below(4);
    for (uint32_t i = 0; i < 4; ++i)
        race_time(rdram, 0x80098e60u + i * 8, random, random.between(-9, 9),
                  random.pick({-32768, -1, 0, 1, 2, 3, 4, 5, 6, 9, 59, 60, 61}));
    // Equal times stay behind the older one.
    if (random.chance(20))
        for (uint32_t i = 2; i < 8; i += 2) {
            const int value = get_half(rdram, 0x80098e60u + player * 8 + i);
            for (uint32_t table = 0; table < 4; ++table) half(rdram, 0x800a4392u + table * 0x6e + i, value);
        }
    half(rdram, 0x800a3a58u, 0);
    return {narrow(random, static_cast<int>(player))};
}

static std::vector<uint32_t> places(uint8_t* rdram, Random& random, unsigned) {
    for (uint32_t i = 0; i < 16; ++i) half(rdram, 0x80098ed0u + i * 2, random.between(-5, 200));
    for (uint32_t i = 0; i < 6; ++i) word(rdram, 0x8013e78cu + i * 4, 0x80167000u + random.below(256) * 4);
    return {narrow(random, random.between(0, 3)), narrow(random, random.between(-100, 400)),
            narrow(random, random.between(-100, 300))};
}

static std::vector<uint32_t> code(uint8_t*, Random& random, unsigned index) {
    // Every minute, second and fraction in turn, then any halfword.
    const auto part = [&](unsigned value) {
        return narrow(random, index < 3600 ? static_cast<int>(value % 60) : static_cast<int>(random.next() >> 16) - 32768);
    };
    return {part(index), part(index / 60 + index * 7), part(index * 13), narrow(random, random.between(-20, 330)),
            narrow(random, random.between(-20, 250))};
}

static std::vector<uint32_t> time_text(uint8_t* rdram, Random& random, unsigned) {
    for (uint32_t i = 0; i < 12; i += 4) word(rdram, 0x801797e0u + i, random.next());
    const auto part = [&] {
        return narrow(random, random.chance(80) ? random.between(0, 60)
                                                : random.pick({-32768, -1, 9, 10, 99, 100, 990, 3000, 32767}));
    };
    return {part(), part(), part()};
}

static std::vector<uint32_t> race_sum(uint8_t* rdram, Random& random, unsigned) {
    half(rdram, 0x800ce78cu, random.pick({-1, 0, 1, 2, 3, 6, 12, 30}));
    const bool endless = random.chance(20);
    for (uint32_t i = 0; i < 4 * 30; ++i)
        race_time(rdram, 0x800988e8u + i * 8, random, random.chance(10) ? random.between(0, 4) : 0,
                  endless ? random.between(20, 59) : random.between(0, 5));
    // A lap that was never timed can hold anything, and carries only once.
    if (random.chance(20))
        for (uint32_t i = 0; i < 4; ++i)
            half(rdram, 0x800988e8u + random.below(480) * 2, static_cast<int>(random.next() >> 16) - 32768);
    for (uint32_t i = 0; i < 16; ++i) half(rdram, 0x80098cb0u + i * 2, random.between(0, 99));
    return {narrow(random, random.between(0, 3))};
}

static std::vector<uint32_t> championship_sum(uint8_t* rdram, Random& random, unsigned) {
    half(rdram, 0x800ce6bau, random.between(-1, 12));
    const int slowest = random.pick({3, 5, 12, 40});
    for (uint32_t i = 0; i < 4 * 12; ++i)
        race_time(rdram, 0x80098ce0u + i * 8, random, random.between(-9, 9),
                  random.chance(4) ? random.pick({-1, -32768, 60, 32767}) : random.between(0, slowest));
    for (uint32_t i = 0; i < 16; ++i) half(rdram, 0x80098e60u + i * 2, random.between(0, 99));
    return {narrow(random, random.between(0, 3))};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80040868, base, 4000, best_five, {}, 1, kInteger) |
           COMPARE_BODY(func_80041C14, base, 1000, places, {}) |
           COMPARE_BODY(func_80041E04, base, 6000, code, {}) |
           COMPARE_BODY(func_8005464C, base, 4000, time_text, {}) |
           COMPARE_BODY(func_8005482C, base, 3000, race_sum, {}) |
           COMPARE_BODY(func_80054BCC, base, 4000, championship_sum, {
               // The round's minutes are checked again after they were added. Nothing
               // in between writes them, so they are still not negative.
               0x800542dc});
}
