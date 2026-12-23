// USA audio synthesizer envelope parity against the generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

#define ENVELOPES(X) X(80080B9C) X(80082160) X(80082188) X(80082274) X(80082354) X(80082524) X(800827BC) X(8008286C)
#define DECLARE(name) PARITY_BODY(func_##name);
ENVELOPES(DECLARE)

constexpr uint32_t kStage = 0x80300000u, kSource = 0x80300100u, kUpdates = 0x80301000u, kChannel = 0x80302000u,
                   kWork = 0x80303000u, kCommands = 0x80310000u;
constexpr uint32_t kRun = 0x80390000u, kSet = 0x80390010u, kSetSelf = 0x80390020u;

// Every service sees the whole envelope, so the order of its changes counts too.
static void log_stage(const char* name, uint8_t* rdram, std::vector<uint32_t> values) {
    for (uint32_t i = 0; i < 0x4c; i += 4) values.push_back(static_cast<uint32_t>(get_word(rdram, kStage + i)));
    record(name, rdram, values);
}
static void run_source(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t buffer = low(ctx->r5), commands = stacked(rdram, ctx, 0x10);
    log_stage("run", rdram, {low(ctx->r4), static_cast<uint32_t>(get_half(rdram, buffer)), low(ctx->r6), low(ctx->r7), commands});
    const uint32_t count = reply(4);
    for (uint32_t i = 0; i < count * 2; ++i) word(rdram, commands + i * 4, reply(0xffffffffu) + i);
    half(rdram, buffer, static_cast<int>(reply(0x10000)));
    ctx->r2 = address(commands + count * 8);
}
static void set_source(uint8_t* rdram, recomp_context* ctx) {
    log_stage("set source", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    ctx->r2 = static_cast<gpr>(reply(5));
}
// Like the real setter, it starts and stops the voice. One without a source stays off.
static void set_self(uint8_t* rdram, recomp_context* ctx) {
    log_stage("set", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    if (low(ctx->r5) == 9 && get_word(rdram, kStage) != 0) word(rdram, kStage + 0x48, 1);
    if (low(ctx->r5) == 4) word(rdram, kStage + 0x48, 0);
    ctx->r2 = static_cast<gpr>(reply(5));
}
extern "C" {
void func_800768B0(uint8_t* rdram, recomp_context* ctx) {
    record("allocate", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
    ctx->r2 = address(0x80340000u + reply(0x1000) * 16);
}
void func_80079950(uint8_t* rdram, recomp_context* ctx) {
    record("physical", rdram, {low(ctx->r4)});
    ctx->r2 = static_cast<gpr>(reply(0x1fffffff));
}
void func_80086A10(uint8_t* rdram, recomp_context* ctx) {
    record("new stage", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)});
}
void func_80079AF0(uint8_t* rdram, recomp_context* ctx) {
    log_stage("free channel", rdram, {low(ctx->r4), low(ctx->r5), static_cast<uint32_t>(get_word(rdram, low(ctx->r5) + 0xd8))});
}
void func_80079B88(uint8_t* rdram, recomp_context* ctx) {
    log_stage("free update", rdram, {low(ctx->r4)});
    word(rdram, low(ctx->r4), reply(0xffffffffu));  // it joins another list
}
}

static void envelope(uint8_t* rdram, Random& random) {
    for (uint32_t i = 0; i < 0x4c; i += 4) word(rdram, kStage + i, random.next());
    for (uint32_t i = 0; i < 0x200; i += 4) word(rdram, kCommands + i, random.next());
    word(rdram, kStage, kSource);
    word(rdram, kStage + 8, kSetSelf);
    word(rdram, kSource + 4, kRun);
    word(rdram, kSource + 8, kSet);
    half(rdram, kStage + 0x18, random.between(0, 127));
    half(rdram, kStage + 0x1a, random.pick({0, 1, 32767, random.between(0, 32767)}));
    for (uint32_t side : {0x1cu, 0x1eu}) half(rdram, kStage + side, random.pick({1, 1, 32767, random.between(-3, 32767)}));
    for (uint32_t side : {0x26u, 0x2cu}) half(rdram, kStage + side, random.pick({0, 0, 1, 1, 2, random.between(-32768, 32767)}));
    word(rdram, kStage + 0x30, static_cast<uint32_t>(random.pick({0, 8, random.between(0, 600)})));
    word(rdram, kStage + 0x34, static_cast<uint32_t>(random.pick({0, 184, random.between(0, 600), random.between(1, 60000)})));
    word(rdram, kStage + 0x38, random.below(2));
    word(rdram, kStage + 0x48, random.chance(85) ? 1 : random.below(3));
    word(rdram, 0x8008d0f0u, random.next());
}

static std::vector<uint32_t> create(uint8_t* rdram, Random& random, unsigned) {
    envelope(rdram, random);
    return {kStage, random.next()};
}
static std::vector<uint32_t> setting(uint8_t* rdram, Random& random, unsigned) {
    envelope(rdram, random);
    if (random.chance(30)) word(rdram, kStage, 0);
    word(rdram, kStage + 0x40, random.chance(50) ? kUpdates : 0);
    return {kStage, static_cast<uint32_t>(random.between(-1, 17)), kUpdates + 0x1c * (1 + random.below(3))};
}

// Numbers of any size; the splitter would never end on an infinite one.
static double wide(uint8_t* rdram, uint32_t at) {
    const uint64_t raw = static_cast<uint64_t>(static_cast<uint32_t>(get_word(rdram, at))) << 32 |
                         static_cast<uint32_t>(get_word(rdram, at + 4));
    double value;
    std::memcpy(&value, &raw, 8);
    return value;
}
template <Body body> static void double_first(uint8_t* rdram, recomp_context* ctx) {
    ctx->f12.d = wide(rdram, kWork);
    body(rdram, ctx);
}
static std::vector<uint32_t> number(uint8_t* rdram, Random& random, unsigned index) {
    double value = static_cast<double>(random.range(-1.0f, 1.0f)) * std::ldexp(1.0, random.between(-40, 40));
    if (random.chance(20)) value = random.pick({0, 1, -1, 2, 4, 32767});
    if (index == 0) value = -0.0;
    if (index % 7 == 0) value = std::ldexp(random.chance(50) ? 1.0 : -1.0, random.between(-60, 60));
    uint64_t raw;
    std::memcpy(&raw, &value, 8);
    word(rdram, kWork, static_cast<uint32_t>(raw >> 32));
    word(rdram, kWork + 4, static_cast<uint32_t>(raw));
    word(rdram, kWork + 8, random.next());
    return {0, 0, kWork + 8};
}
static std::vector<uint32_t> power(uint8_t* rdram, Random& random, unsigned index) {
    number(rdram, random, index);
    return {0, 0, random.chance(15) ? 0 : random.chance(80) ? random.below(32) : random.next()};
}

// The original of these three takes its arguments in registers outside the usual
// convention. So do the entries in the guest source, and both run through these.
template <Body body> static void ramp_registers(uint8_t* rdram, recomp_context* ctx) {
    ctx->f14.d = wide(rdram, kWork);
    ctx->f16.d = wide(rdram, kWork + 8);
    ctx->r17 = ctx->r5;
    body(rdram, ctx);
}
static std::vector<uint32_t> ramp(uint8_t* rdram, Random& random, unsigned) {
    for (uint32_t i = 0; i < 2; ++i) {
        const double value = random.pick({0, 1, 2, 32767, random.between(-100, 32767), random.between(1, 32767)});
        uint64_t raw;
        std::memcpy(&raw, &value, 8);
        word(rdram, kWork + i * 8, static_cast<uint32_t>(raw >> 32));
        word(rdram, kWork + i * 8 + 4, static_cast<uint32_t>(raw));
    }
    word(rdram, kWork + 0x10, random.next());
    const int samples = random.pick({0, 184, random.between(1, 16), random.between(8, 2000), random.between(8, 2000000), 0x7fffffff});
    return {static_cast<uint32_t>(samples), kWork + 0x10 + random.below(2) * 2};
}
static std::vector<uint32_t> volume(uint8_t*, Random& random, unsigned) {
    float_arguments = {static_cast<float>(random.between(-3, 32767)), 0.0f};
    // A negative time runs through all 32 passes.
    const int elapsed = random.chance(10) ? -random.between(1, 100000) : random.chance(50) ? random.between(0, 400) : random.between(0, 100000);
    return {static_cast<uint32_t>(elapsed), static_cast<uint32_t>(random.pick({0, 0, 1, 1, 2, -1, random.between(-32768, 32767)})),
            random.below(0x10000)};
}
template <Body body> static void mix_registers(uint8_t* rdram, recomp_context* ctx) {
    ctx->r19 = ctx->r4;
    ctx->r22 = ctx->r5;
    ctx->r16 = ctx->r6;
    ctx->r21 = ctx->r7;
    ctx->r7 = address(stacked(rdram, ctx, 0x10));
    ctx->r8 = address(stacked(rdram, ctx, 0x14));
    body(rdram, ctx);
}
static std::vector<uint32_t> part(uint8_t* rdram, Random& random, unsigned) {
    envelope(rdram, random);
    half(rdram, kWork, random.between(-32768, 32767));
    half(rdram, kWork + 0x10, random.pick({0, 16, 2 * random.between(0, 160), random.between(-32768, 32767)}));
    return {kStage, kWork, kWork + 0x10, random.chance(10) ? 0 : static_cast<uint32_t>(random.between(1, 184)), random.next(), kCommands};
}

static std::vector<uint32_t> voice(uint8_t* rdram, Random& random, unsigned index) {
    envelope(rdram, random);
    if (random.chance(20)) word(rdram, kSource + 0x50, 0);
    const int count = random.chance(15) ? 0 : random.between(1, 5), samples = random.pick({0, 16, 160, 184, random.between(1, 320)});
    int time = random.chance(95) ? random.between(0, 1000000) : random.between(-2000000000, 2000000000);
    const uint32_t start = static_cast<uint32_t>(time);
    word(rdram, kStage + 0x3c, count ? kUpdates : 0);
    word(rdram, kStage + 0x40, count ? kUpdates + 0x1c * static_cast<uint32_t>(count - 1) : 0);
    for (int i = 0; i < count; ++i) {
        const uint32_t update = kUpdates + 0x1c * static_cast<uint32_t>(i);
        for (uint32_t offset = 0; offset < 0x1c; offset += 4) word(rdram, update + offset, random.next());
        word(rdram, update, i + 1 < count ? update + 0x1c : 0);
        time += random.pick({0, random.between(0, 60), random.between(0, 200), random.chance(5) ? 100000 : 8});
        word(rdram, update + 4, static_cast<uint32_t>(time));
        const int kind = index < 400 ? static_cast<int>(index % 20) - 1 : random.pick({0, 7, 11, 11, 11, 12, 12, 13, 13, 14, 15, 16, 16});
        half(rdram, update + 8, kind);
        half(rdram, update + 10, random.chance(20) ? 1 : 0);
        if (kind == 0) word(rdram, update + 0xc, kChannel);
        if (kind == 11) {
            word(rdram, update + 0xc, static_cast<uint32_t>(random.between(0, 32767)));
            word(rdram, update + 0x10, static_cast<uint32_t>(random.pick({0, 184, random.between(1, 5000)})));
        }
        if (kind == 12) word(rdram, update + 0xc, random.below(128));
        if (kind == 16) word(rdram, update + 0xc, random.below(128));
        if (kind == 13) {
            half(rdram, update + 0x10, random.between(0, 32767));
            byte(rdram, update + 0x12, static_cast<int>(random.below(128)));
            byte(rdram, update + 0x13, static_cast<int>(random.below(random.chance(95) ? 128 : 256)));
            word(rdram, update + 0x14, static_cast<uint32_t>(random.pick({0, 0, 184, random.between(1, 5000)})));
        }
    }
    if (count && random.chance(10)) {  // a voice with nothing before it only takes updates
        word(rdram, kStage, 0);
        word(rdram, kStage + 0x48, 0);
        for (int i = 0; i < count; ++i) {
            const uint32_t update = kUpdates + 0x1c * static_cast<uint32_t>(i);
            half(rdram, update + 8, i + 1 < count ? 11 : 13);
        }
    }
    word(rdram, kChannel + 0xd8, random.next());
    return {kStage, random.next(), static_cast<uint32_t>(samples), start, kCommands};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    indirect = {{kRun, run_source}, {kSet, set_source}, {kSetSelf, set_self}};
    int failed = 0;
#define COMPARE_WITH(caller, symbol, ...) \
    compare(#symbol, caller<symbol>, caller<symbol##_reference>, base, __VA_ARGS__)
    failed |= COMPARE_BODY(func_80080B9C, base, 200, create, {});
    failed |= COMPARE_BODY(func_80082274, base, 2000, setting, {}, 1, kInteger);
    failed |= COMPARE_WITH(double_first, func_80082160, 4000, power, {}, 1, kDouble);
    failed |= COMPARE_WITH(double_first, func_80082188, 4000, number, {}, 1, kDouble);
    failed |= COMPARE_WITH(ramp_registers, func_80082354, 20000, ramp, {}, 1, kInteger);
    // The low part of the rate is unsigned.
    failed |= COMPARE_BODY(func_800827BC, base, 10000, volume, {0x80081bfcu}, 1, kFloat);
    failed |= COMPARE_WITH(mix_registers, func_80082524, 10000, part, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_8008286C, base, 20000, voice, {}, 1, kInteger);
    return failed;
}
