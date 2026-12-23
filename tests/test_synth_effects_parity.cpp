// USA audio synthesizer echo parity against the generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

#define EFFECTS(X) X(80080C40) X(80080CE0) X(80086A30) X(80086AD8) X(80086B90) X(80086D18) X(80086EA4) X(800870C8) \
    X(80087324) X(8008733C)
#define DECLARE(name) PARITY_BODY(func_##name);
EFFECTS(DECLARE)

constexpr uint32_t kEffect = 0x80300000u, kSource = 0x80300100u, kBuffer = 0x80300200u, kSettings = 0x80300300u,
                   kSetup = 0x80300400u, kTaps = 0x80301000u, kFilters = 0x80302000u, kResamplers = 0x80303000u,
                   kMixer = 0x80304000u, kLine = 0x80320000u, kCommands = 0x80310000u, kRun = 0x80390000u;

static void run_source(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t commands = stacked(rdram, ctx, 0x10);
    record("run", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), commands});
    const uint32_t count = reply(4);
    for (uint32_t i = 0; i < count * 2; ++i) word(rdram, commands + i * 4, reply(0xffffffffu) + i);
    ctx->r2 = address(commands + count * 8);
}
extern "C" {
void func_800768B0(uint8_t* rdram, recomp_context* ctx) {
    record("allocate", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
    ctx->r2 = address(0x80340000u + static_cast<uint32_t>(calls.size()) * 0x5000u);
}
void func_80079950(uint8_t* rdram, recomp_context* ctx) {
    record("physical", rdram, {low(ctx->r4)});
    ctx->r2 = static_cast<gpr>(reply(0x1fffffff));
}
void func_80086A10(uint8_t* rdram, recomp_context* ctx) {
    record("new stage", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)});
    for (uint32_t i = 0; i < 0x14; i += 4) word(rdram, low(ctx->r4) + i, reply(0xffffffffu) + i);
}
}

static void noise(uint8_t* rdram, Random& random, uint32_t start, uint32_t size) {
    for (uint32_t i = 0; i < size; i += 4) word(rdram, start + i, random.next());
}
static int age(Random& random, int length) {
    return random.chance(80) ? 8 * random.between(0, length / 8) : random.between(0, length);
}
// An effect in use: a ring, up to six taps, some with a filter or a chorus.
static void effect(uint8_t* rdram, Random& random, int length) {
    noise(rdram, random, kEffect, 0x2c);
    noise(rdram, random, kTaps, 7 * 0x28);
    noise(rdram, random, kFilters, 7 * 0x30);
    noise(rdram, random, kResamplers, 7 * 0x34);
    noise(rdram, random, kCommands, 0x300);
    word(rdram, kEffect, kSource);
    word(rdram, kSource + 4, kRun);
    word(rdram, kEffect + 0x14, kLine);
    word(rdram, kEffect + 0x18, kLine + 2 * static_cast<uint32_t>(random.chance(70) ? 8 * random.between(0, length / 8) : random.between(0, length)));
    word(rdram, kEffect + 0x1c, static_cast<uint32_t>(length));
    word(rdram, kEffect + 0x20, kTaps);
    byte(rdram, kEffect + 0x24, random.between(0, 6));
    for (uint32_t i = 0; i < 7; ++i) {
        const uint32_t tap = kTaps + i * 0x28;
        const int input = age(random, length - 200), output = random.between(input + 1, length);
        word(rdram, tap, static_cast<uint32_t>(input));
        word(rdram, tap + 4, static_cast<uint32_t>(random.chance(80) ? (output + 7) & ~7 : output));
        if (random.chance(8)) {  // the next tap reads where the original looks for this one
            word(rdram, tap, 0);
            word(rdram, tap + 4, 0);
        }
        for (uint32_t gain : {8u, 10u, 12u}) if (random.chance(35)) half(rdram, tap + gain, 0);
        floating(rdram, tap + 0x10, random.range(0.0f, 0.004f));
        floating(rdram, tap + 0x14, random.range(-2.0f, 2.0f));
        word(rdram, tap + 0x18, static_cast<uint32_t>(random.between(-30, 30)));
        floating(rdram, tap + 0x1c, random.range(0.0f, 20.0f));
        word(rdram, tap + 0x20, random.chance(35) ? kFilters + i * 0x30 : 0);
        word(rdram, tap + 0x24, random.chance(35) && get_word(rdram, tap + 4) != get_word(rdram, tap) ? kResamplers + i * 0x34 : 0);
        floating(rdram, kResamplers + i * 0x34 + 0x20, random.range(0.0f, 1.0f));
    }
}
static int block(Random& random) { return random.pick({16, 160, 160, 184, random.between(1, 320)}); }
static uint32_t place(uint8_t* rdram, Random& random, int length) {
    return static_cast<uint32_t>(get_word(rdram, kEffect + 0x18)) - 2 * static_cast<uint32_t>(random.between(0, length));
}

static std::vector<uint32_t> filter(uint8_t* rdram, Random& random, unsigned index) {
    noise(rdram, random, kFilters, 0x30);
    noise(rdram, random, kCommands, 0x20);
    half(rdram, kFilters, random.chance(70) ? random.between(0, 32767) : static_cast<int>(index));
    return {kFilters};
}
static std::vector<uint32_t> run_filter(uint8_t* rdram, Random& random, unsigned index) {
    filter(rdram, random, index);
    return {kFilters, random.chance(80) ? random.below(0x1000) : random.next(), static_cast<uint32_t>(block(random)), kCommands};
}
static std::vector<uint32_t> chorus(uint8_t* rdram, Random& random, unsigned) {
    effect(rdram, random, 2048);
    if (random.chance(20)) floating(rdram, kTaps + 0x14, random.range(1.9f, 2.0f));
    if (random.chance(5)) floating(rdram, kTaps + 0x14, 2.0f), floating(rdram, kTaps + 0x10, 0.0f);
    return {kTaps, static_cast<uint32_t>(block(random))};
}
static std::vector<uint32_t> line_part(uint8_t* rdram, Random& random, unsigned) {
    const int length = random.pick({400, 2160, 8000, random.between(400, 4000)});
    effect(rdram, random, length);
    return {kEffect, place(rdram, random, length), random.chance(80) ? random.below(0x1000) : random.next(),
            static_cast<uint32_t>(block(random)), kCommands};
}
static std::vector<uint32_t> tap_output(uint8_t* rdram, Random& random, unsigned) {
    const int length = random.pick({400, 2160, 8000, random.between(400, 4000)});
    effect(rdram, random, length);
    return {kEffect, kTaps + 0x28 * random.below(6), random.pick({0, 0x140, 0x280, 0x6c0}), static_cast<uint32_t>(block(random)), kCommands};
}
static std::vector<uint32_t> run_effect(uint8_t* rdram, Random& random, unsigned) {
    effect(rdram, random, random.pick({400, 2160, 8000, random.between(400, 4000)}));
    return {kEffect, kBuffer, static_cast<uint32_t>(block(random)), random.next(), kCommands};
}
static std::vector<uint32_t> source(uint8_t* rdram, Random& random, unsigned) {
    effect(rdram, random, 2160);
    return {kEffect, random.below(4), random.next()};
}
static std::vector<uint32_t> change(uint8_t* rdram, Random& random, unsigned) {
    effect(rdram, random, 2160);
    word(rdram, 0x8008d0f0u, kMixer);
    word(rdram, kMixer + 0x44, static_cast<uint32_t>(random.pick({8000, 22047, 32000, 44100})));
    const uint32_t tap = kTaps + 0x28 * random.below(6);
    if (random.chance(10)) {  // the difference of the ages is unsigned
        const int input = get_word(rdram, tap);
        word(rdram, tap, static_cast<uint32_t>(get_word(rdram, tap + 4)));
        word(rdram, tap + 4, static_cast<uint32_t>(input));
    }
    word(rdram, kBuffer, random.chance(70) ? static_cast<uint32_t>(random.between(-40000, 40000)) : random.next());
    return {kEffect, static_cast<uint32_t>(random.between(-6, 49)), kBuffer};
}
static std::vector<uint32_t> create(uint8_t* rdram, Random& random, unsigned index) {
    noise(rdram, random, kEffect, 0x2c);
    noise(rdram, random, kSettings, 0x30);
    word(rdram, kSettings + 0x18, static_cast<uint32_t>(random.pick({8000, 22047, 32000, 44100})));
    const int kind = index < 16 ? static_cast<int>(index) : random.chance(85) ? 6 : random.between(0, 255);
    byte(rdram, kSettings + 0x1c, kind);
    word(rdram, kSettings + 0x20, kSetup);
    const int count = random.between(0, 4), length = 8 * random.between(0, 200);
    word(rdram, kSetup, static_cast<uint32_t>(count) + (random.chance(10) ? 0x100 : 0));
    word(rdram, kSetup + 4, static_cast<uint32_t>(length));
    for (uint32_t i = 0; i < 5; ++i) {
        const uint32_t tap = kSetup + 8 + i * 0x20;
        const int input = random.between(0, 1000);
        word(rdram, tap, static_cast<uint32_t>(input));
        word(rdram, tap + 4, static_cast<uint32_t>(random.chance(90) ? input + random.between(0, 1000) : random.between(0, 1000)));
        for (uint32_t gain : {8u, 12u, 16u}) word(rdram, tap + gain, static_cast<uint32_t>(random.between(-40000, 40000)));
        word(rdram, tap + 20, random.chance(50) ? 0 : static_cast<uint32_t>(random.between(1, 20000)));
        word(rdram, tap + 24, static_cast<uint32_t>(random.between(0, 5000)));
        word(rdram, tap + 28, random.chance(50) ? 0 : static_cast<uint32_t>(random.between(1, 40000)));
    }
    return {kEffect, kSettings, random.next()};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    indirect = {{kRun, run_source}};
    int failed = 0;
    // The listed outcomes test a constant loop start and a number below 8.
    failed |= COMPARE_BODY(func_80080C40, base, 4000, filter, {0x800800adu});
    failed |= COMPARE_BODY(func_80080CE0, base, 4000, create, {});
    failed |= COMPARE_BODY(func_80086A30, base, 4000, chorus, {}, 1, kFloat);
    failed |= COMPARE_BODY(func_80086AD8, base, 2000, run_filter, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80086B90, base, 4000, line_part, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80086D18, base, 4000, line_part, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80086EA4, base, 10000, tap_output, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_800870C8, base, 6000, change, {0x800864e1u}, 1, kInteger);
    failed |= COMPARE_BODY(func_80087324, base, 200, source, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_8008733C, base, 12000, run_effect, {}, 1, kInteger);
    return failed;
}
