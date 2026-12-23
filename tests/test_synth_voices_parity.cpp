// USA audio synthesizer sample stage parity against the generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

#define STAGES(X) X(80080980) X(800809C4) X(80080A18) X(80080A6C) X(80080AF4) X(800811C0) X(800811F0) X(80081310) \
    X(800814E4) X(80081890) X(800819BC) X(80081E60) X(80081F4C) X(80082DC0) X(80082DF0) X(80082ED0) X(80082F04) \
    X(80086990) X(80086A10)
#define DECLARE(name) PARITY_BODY(func_##name);
STAGES(DECLARE)

constexpr uint32_t kStage = 0x80300000u, kBuffer = 0x80300800u, kWave = 0x80301000u, kLoop = 0x80301100u,
                   kBook = 0x80301200u, kLoopState = 0x80301300u, kSources = 0x80302000u, kCommands = 0x80310000u;
constexpr uint32_t kRun = 0x80390000u, kSet = 0x80390010u, kFetch = 0x80390020u, kNewFetch = 0x80390030u;

// A source stage: it logs what it was asked, moves the buffer and appends commands.
// The buffer is on the stack for one caller, so its value identifies it.
static void run_source(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t buffer = low(ctx->r5), commands = stacked(rdram, ctx, 0x10);
    record("run", rdram, {low(ctx->r4), static_cast<uint32_t>(get_half(rdram, buffer)), low(ctx->r6), low(ctx->r7), commands,
                          static_cast<uint32_t>(get_word(rdram, kStage + 0x18)), static_cast<uint32_t>(get_word(rdram, kStage + 0x20))});
    const uint32_t count = reply(4);
    for (uint32_t i = 0; i < count * 2; ++i) word(rdram, commands + i * 4, reply(0xffffffffu) + i);
    half(rdram, buffer, static_cast<int>(reply(0x10000)));
    ctx->r2 = address(commands + count * 8);
}
static void set_source(uint8_t* rdram, recomp_context* ctx) {
    record("set", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    ctx->r2 = static_cast<gpr>(reply(5));
}
// The samples may arrive at any address.
static void fetch(uint8_t* rdram, recomp_context* ctx) {
    record("fetch", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    ctx->r2 = address(0x00200000u + reply(0x10000) * (reply(3) ? 1 : 8));
}
static void new_fetch(uint8_t* rdram, recomp_context* ctx) {
    record("new fetch", rdram, {low(ctx->r4)});
    word(rdram, low(ctx->r4), reply(0xffffffffu));
    ctx->r2 = address(0x80000000u + reply(0x100000));
}
extern "C" {
void do_break(uint32_t) { std::abort(); }
void func_800768B0(uint8_t* rdram, recomp_context* ctx) {
    record("allocate", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
    ctx->r2 = address(0x80340000u + reply(0x1000) * 16);
}
void func_80079950(uint8_t* rdram, recomp_context* ctx) {
    record("physical", rdram, {low(ctx->r4)});
    ctx->r2 = static_cast<gpr>(reply(0x1fffffff));
}
}

static void noise(uint8_t* rdram, Random& random) {
    for (uint32_t i = 0; i < 0x60; i += 4) word(rdram, kStage + i, random.next());
    for (uint32_t i = 0; i < 0x100; i += 4) word(rdram, kCommands + i, random.next());
    half(rdram, kBuffer, random.between(-32768, 32767));
    if (random.chance(80)) half(rdram, kBuffer, random.pick({0, 0x140, 0x440, 0x6c0, 8 * random.between(0, 200)}));
}
static void source_stage(uint8_t* rdram, uint32_t stage) {
    word(rdram, stage + 4, kRun);
    word(rdram, stage + 8, kSet);
}
static std::vector<uint32_t> run_arguments(Random& random, int samples) {
    return {kStage, kBuffer, static_cast<uint32_t>(samples), random.next(), kCommands};
}

static std::vector<uint32_t> create(uint8_t* rdram, Random& random, unsigned) {
    noise(rdram, random);
    return {kStage, kSources + random.below(64) * 4, random.next(), random.next()};
}
static std::vector<uint32_t> create_reader(uint8_t* rdram, Random& random, unsigned) {
    noise(rdram, random);
    return {kStage, kNewFetch, random.next()};
}
static std::vector<uint32_t> setting(uint8_t* rdram, Random& random, unsigned) {
    noise(rdram, random);
    word(rdram, kStage, random.chance(70) ? kSources : 0);
    source_stage(rdram, kSources);
    return {kStage, static_cast<uint32_t>(random.between(-1, 17)), random.next()};
}
static std::vector<uint32_t> mixer(uint8_t* rdram, Random& random, unsigned) {
    noise(rdram, random);
    word(rdram, kStage + 0x14, static_cast<uint32_t>(random.between(0, 6)));
    word(rdram, kStage + 0x1c, kSources);
    for (uint32_t i = 0; i < 8; ++i) {
        word(rdram, kSources + i * 4, kSources + 0x100 + random.below(8) * 0x40);
        source_stage(rdram, kSources + 0x100 + i * 0x40);
    }
    word(rdram, kStage, kSources + 0x100);
    return run_arguments(random, random.pick({0, 16, 80, 160, random.between(-20, 40000)}));
}
static std::vector<uint32_t> mixer_setting(uint8_t* rdram, Random& random, unsigned) {
    mixer(rdram, random, 0);
    return {kStage, static_cast<uint32_t>(random.pick({0, 1, 2, 2, 3, 6})), random.next()};
}

// A sound near its loop or its end. Frame counts stay small enough for the
// microcode's 4 KB, but any start, length and repeat count can occur.
static void sound_reader(uint8_t* rdram, Random& random, bool packed) {
    noise(rdram, random);
    for (uint32_t i = 0; i < 0x40; i += 4) {
        word(rdram, kWave + i, random.next());
        word(rdram, kLoop + i, random.next());
        word(rdram, kBook + i, random.next());
        word(rdram, kLoopState + i, random.next());
    }
    const uint32_t samples = 0x00400000u + random.below(4096) * (random.chance(50) ? 2 : 1);
    const int length = random.between(1, 40) * (random.chance(30) ? 1 : 16);
    const int size = packed ? (length + 15) / 16 * 9 : length * 2;
    word(rdram, kWave, samples);
    word(rdram, kWave + 4, static_cast<uint32_t>(size + (packed && random.chance(20) ? random.between(0, 8) : 0)));
    byte(rdram, kWave + 8, packed ? 0 : 1);
    word(rdram, kWave + 0xc, random.chance(70) ? kLoop : 0);
    word(rdram, kWave + 0x10, kBook);
    word(rdram, kBook, static_cast<uint32_t>(random.between(1, 4)));
    word(rdram, kBook + 4, static_cast<uint32_t>(random.between(1, 8)));
    const int start = random.between(0, length - 1), end = random.between(start + 1, length);
    const uint32_t repeats = static_cast<uint32_t>(random.pick({0, 0, 1, 2, 5, -1, -1}));
    word(rdram, kLoop, static_cast<uint32_t>(start));
    word(rdram, kLoop + 4, static_cast<uint32_t>(end));
    word(rdram, kLoop + 8, repeats);

    word(rdram, kStage + 0x1c, static_cast<uint32_t>(start));
    word(rdram, kStage + 0x20, static_cast<uint32_t>(end));
    word(rdram, kStage + 0x24, repeats);
    word(rdram, kStage + 0x18, kLoopState);
    word(rdram, kStage + 0x28, kWave);
    word(rdram, kStage + 0x30, kFetch);
    // Mostly inside the loop; past its end the first part is empty.
    // A position just below 2^32 wraps, so the first part can cover the request.
    int position = random.chance(90) ? random.between(0, end) : random.between(0, length + 40);
    if (random.chance(3)) position = -random.between(1, 200);
    word(rdram, kStage + 0x38, static_cast<uint32_t>(position));
    word(rdram, kStage + 0x3c, static_cast<uint32_t>(random.chance(30) ? 0 : position & 15));
    word(rdram, kStage + 0x40, random.below(2));
    word(rdram, kStage + 0x44, samples + static_cast<uint32_t>(packed ? position / 16 * 9 : position * 2));
}
static std::vector<uint32_t> packed_sound(uint8_t* rdram, Random& random, unsigned) {
    sound_reader(rdram, random, true);
    return run_arguments(random, random.chance(3) ? 0 : random.between(1, random.chance(50) ? 24 : 320));
}
static std::vector<uint32_t> plain_sound(uint8_t* rdram, Random& random, unsigned) {
    sound_reader(rdram, random, false);
    return run_arguments(random, random.chance(3) ? 0 : random.between(1, random.chance(50) ? 24 : 320));
}
static std::vector<uint32_t> reader_setting(uint8_t* rdram, Random& random, unsigned) {
    sound_reader(rdram, random, true);
    byte(rdram, kWave + 8, random.pick({0, 0, 1, 1, 2, 255}));
    word(rdram, kWave + 4, random.chance(80) ? random.below(100000) : random.next());
    if (random.chance(10)) word(rdram, kStage + 0x28, 0);
    return {kStage, static_cast<uint32_t>(random.pick({0, 1, 4, 4, 5, 5, 5, 9})), kWave};
}
// Arguments in the order of s0..s6.
static std::vector<uint32_t> frames(uint8_t* rdram, Random& random, unsigned) {
    sound_reader(rdram, random, true);
    const int samples = random.between(0, 320), size = (samples + 15) / 16 * 9;
    return {kCommands, static_cast<uint32_t>(random.chance(10) ? -random.between(0, 90) : size), kStage,
            random.chance(50) ? 0 : random.next(), random.chance(80) ? random.below(4) : random.next(),
            random.chance(70) ? random.below(0x1000) : random.next(), static_cast<uint32_t>(samples)};
}
// The original of this function takes its arguments in saved registers. So does
// the entry in the guest source, and both run through this caller.
template <Body body> static void in_saved_registers(uint8_t* rdram, recomp_context* ctx) {
    gpr* const saved[] = {&ctx->r16, &ctx->r17, &ctx->r18, &ctx->r19, &ctx->r20, &ctx->r21, &ctx->r22};
    const gpr values[] = {ctx->r4, ctx->r5, ctx->r6, ctx->r7, address(stacked(rdram, ctx, 0x10)),
                          address(stacked(rdram, ctx, 0x14)), address(stacked(rdram, ctx, 0x18))};
    for (int i = 0; i < 7; ++i) *saved[i] = values[i];
    body(rdram, ctx);
}

static std::vector<uint32_t> resample(uint8_t* rdram, Random& random, unsigned) {
    noise(rdram, random);
    word(rdram, kStage, kSources);
    source_stage(rdram, kSources);
    floating(rdram, kStage + 0x18, random.chance(80) ? random.range(0.0f, 2.2f) : random.range(1.9998f, 2.0f));
    if (random.chance(10)) floating(rdram, kStage + 0x18, static_cast<float>(random.pick({0, 1, 2, 64})));
    floating(rdram, kStage + 0x20, random.range(0.0f, 1.0f));
    word(rdram, kStage + 0x1c, random.chance(20) ? 1 : 0);
    word(rdram, kStage + 0x24, random.chance(90) ? random.below(2) : random.next());
    return run_arguments(random, random.chance(5) ? 0 : random.between(1, 320));
}
static std::vector<uint32_t> copy(uint8_t* rdram, Random& random, unsigned) {
    for (uint32_t i = 0; i < 0x80; i += 4) word(rdram, kWave + i, random.next());
    const uint32_t source = kWave + random.below(8), target = random.chance(50) ? source + random.below(8) : kSources + random.below(8);
    return {source, target, static_cast<uint32_t>(random.between(-2, 70))};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    indirect = {{kRun, run_source}, {kSet, set_source}, {kFetch, fetch}, {kNewFetch, new_fetch}};
    int failed = 0;
    failed |= COMPARE_BODY(func_80080980, base, 200, create, {});
    failed |= COMPARE_BODY(func_800809C4, base, 200, create, {});
    failed |= COMPARE_BODY(func_80080A18, base, 200, create, {});
    failed |= COMPARE_BODY(func_80080A6C, base, 200, create, {});
    failed |= COMPARE_BODY(func_80080AF4, base, 200, create_reader, {});
    failed |= COMPARE_BODY(func_80086A10, base, 200, create, {});
    failed |= COMPARE_BODY(func_800811C0, base, 500, mixer_setting, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80082DC0, base, 500, mixer_setting, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_800811F0, base, 2000, mixer, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80082DF0, base, 2000, mixer, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80082ED0, base, 500, setting, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80082F04, base, 2000, mixer, {}, 1, kInteger);
    // Checks of a division by the constant 9.
    failed |= COMPARE_BODY(func_80081310, base, 4000, reader_setting,
                           {0x80080780u, 0x80080790u, 0x80080798u, 0x80080799u});
    // Neither a negative load nor silence longer than the request can occur.
    failed |= COMPARE_BODY(func_800814E4, base, 12000, plain_sound, {0x80080b89u, 0x80080c3cu}, 1, kInteger);
    failed |= compare("func_80081890", in_saved_registers<func_80081890>, in_saved_registers<func_80081890_reference>,
                      base, 4000, frames, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_800819BC, base, 12000, packed_sound, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80081E60, base, 2000, setting, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80081F4C, base, 6000, resample, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80086990, base, 2000, copy, {});
    return failed;
}
