// USA sound-effect request parity against the generated ROM oracles. The port's
// engine sounds were hooks that read and changed the caller's stack arguments.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_80066EB4);
PARITY_BODY(func_80066F84);
PARITY_BODY(func_800670BC);
PARITY_BODY(func_800671F8);
PARITY_BODY(func_800673A0);

constexpr uint32_t kSlots = 0x8010e270u, kCount = 0x8008c1a0u, kPlayer = 0x8008c1acu, kVolume = 0x800a2be2u;
enum { START, CHANGE, STOP, START_LATER };

// Set by the test: does the port play this sound itself?
static bool host_plays = false;

static void request(uint8_t* rdram, std::vector<uint32_t> arguments) { record("engine sound", rdram, std::move(arguments)); }

static uint32_t stack_half(uint8_t* rdram, recomp_context* ctx, int at) { return static_cast<uint32_t>(static_cast<int32_t>(MEM_H(at, ctx->r29))); }

static void started(uint8_t* rdram, recomp_context* ctx, uint32_t kind) {
    request(rdram, {kind, low(MEM_W(0x18, ctx->r29)), low(MEM_W(0x1c, ctx->r29)), stack_half(rdram, ctx, 0x22),
                    MEM_BU(0x27, ctx->r29), 0, kind == START_LATER ? low(MEM_W(0x2c, ctx->r29)) : 0});
    if (host_plays) MEM_H(0x22, ctx->r29) = 0;
}

#define SELECTED(name, arguments) \
    void name(uint8_t* rdram, recomp_context* ctx) { registers(#name, rdram, ctx, arguments); }

static void registers(const char* name, uint8_t* rdram, recomp_context* ctx, int count) {
    const uint32_t all[] = {low(ctx->r4), low(ctx->r5)};
    record(name, rdram, std::vector<uint32_t>(all, all + count));
}

extern "C" {
void lambo_test_engine_start(uint8_t* rdram, recomp_context* ctx) { started(rdram, ctx, START); }
void lambo_test_engine_start_later(uint8_t* rdram, recomp_context* ctx) { started(rdram, ctx, START_LATER); }
void lambo_test_engine_change(uint8_t* rdram, recomp_context* ctx) {
    request(rdram, {CHANGE, low(MEM_W(0x18, ctx->r29)), low(MEM_W(0x20, ctx->r29)), stack_half(rdram, ctx, 0x26),
                    MEM_BU(0x2b, ctx->r29), MEM_BU(0x1f, ctx->r29), 0});
    if (host_plays) MEM_H(0x26, ctx->r29) = 0;
}
void lambo_test_engine_stop(uint8_t* rdram, recomp_context* ctx) {
    request(rdram, {STOP, low(MEM_W(0x18, ctx->r29)), 0, 0, 0, 0, 0});
}
void lambo_test_engine_reset(uint8_t* rdram) { record("engine reset", rdram, {}); }
void lambo_engine_sound(uint8_t* rdram, recomp_context* ctx) {
    request(rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10),
                    stacked(rdram, ctx, 0x14), stacked(rdram, ctx, 0x18)});
    ctx->r2 = host_plays;
}
void lambo_engine_sound_reset(uint8_t* rdram, recomp_context*) { lambo_test_engine_reset(rdram); }

SELECTED(func_80077310, 2)
SELECTED(func_80077360, 1)
SELECTED(func_80077390, 2)
SELECTED(func_800773D0, 2)
SELECTED(func_80077430, 2)
SELECTED(func_80077490, 2)
SELECTED(func_800774F0, 2)
SELECTED(func_80077550, 1)
SELECTED(func_800775C0, 2)
SELECTED(func_80077610, 1)
void func_800773B0(uint8_t* rdram, recomp_context* ctx) {
    registers("func_800773B0", rdram, ctx, 1);
    ctx->r2 = reply(3);
}
void func_80067428(uint8_t* rdram, recomp_context* ctx) {
    registers("func_80067428", rdram, ctx, 1);
    ctx->r2 = reply(2);
}
}

static uint32_t sound_number(uint8_t* rdram, Random& random) {
    host_plays = random.chance(40);
    word(rdram, kPlayer, 0x80110000u + random.below(16) * 0x40);
    half(rdram, kVolume, random.chance(20) ? 0 : random.between(1, 100));
    for (uint32_t i = 0; i < 80; ++i) half(rdram, kSlots + i * 2, random.chance(15) ? -1 : random.between(0, 40));
    word(rdram, kCount, random.chance(20) ? 0 : random.below(20));
    return random.chance(50) ? 0x3e + random.below(4) : random.below(80);
}

static uint32_t loudness(Random& random) {
    return random.chance(20) ? random.next() : static_cast<uint32_t>(random.between(-32768, 32767));
}

static uint32_t pitch(Random& random) { return bits(random.range(0.0f, 3.0f)); }

static std::vector<uint32_t> start(uint8_t* rdram, Random& random, unsigned) {
    const uint32_t sound = sound_number(rdram, random);
    return {sound, pitch(random), loudness(random), random.next() & 0x1ff, random.next() & 0x1ff, random.below(1000000)};
}

static std::vector<uint32_t> change(uint8_t* rdram, Random& random, unsigned) {
    const uint32_t sound = sound_number(rdram, random);
    return {sound, random.below(8), pitch(random), loudness(random), random.next() & 0x1ff};
}

static std::vector<uint32_t> number(uint8_t* rdram, Random& random, unsigned) { return {sound_number(rdram, random)}; }

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80066F84, base, 4000, start, {}) || COMPARE_BODY(func_800670BC, base, 4000, start, {}) ||
           COMPARE_BODY(func_800671F8, base, 4000, change, {}) || COMPARE_BODY(func_800673A0, base, 4000, number, {}) ||
           COMPARE_BODY(func_80066EB4, base, 4000, number, {
               // Both loops check again for a count of zero, which the entry check excludes.
               0x800662d9, 0x80066321});
}
