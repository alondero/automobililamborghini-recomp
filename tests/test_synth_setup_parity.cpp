// USA audio synthesizer assembly parity against the generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_80079E70);
PARITY_BODY(func_80081120);

constexpr uint32_t kSynthesizer = 0x80300000u, kSettings = 0x80300100u, kBuses = 0x80301000u;

// Every service sees the synthesizer, so the order of its changes counts too.
static void log_service(const char* name, uint8_t* rdram, std::vector<uint32_t> values) {
    for (uint32_t i = 0; i < 0x4c; i += 4) values.push_back(static_cast<uint32_t>(get_word(rdram, kSynthesizer + i)));
    record(name, rdram, values);
}
#define SERVICE2(symbol, name) void symbol(uint8_t* rdram, recomp_context* ctx) { \
    log_service(name, rdram, {low(ctx->r4), low(ctx->r5)}); \
    if (low(ctx->r4) != 0x80000000u) word(rdram, low(ctx->r4), reply(0xffffffffu)); }
#define SERVICE3(symbol, name) void symbol(uint8_t* rdram, recomp_context* ctx) { \
    log_service(name, rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)}); \
    word(rdram, low(ctx->r4) + 4, reply(0xffffffffu)); \
    ctx->r2 = static_cast<gpr>(reply(3)); }
extern "C" {
void func_800768B0(uint8_t* rdram, recomp_context* ctx) {
    log_service("allocate", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
    const uint32_t memory = 0x80340000u + static_cast<uint32_t>(calls.size() % 64) * 0x4000u;
    word(rdram, memory, reply(0xffffffffu));
    ctx->r2 = address(memory);
}
void func_800798C0(uint8_t* rdram, recomp_context* ctx) {
    log_service("link", rdram, {low(ctx->r4), low(ctx->r5)});
    word(rdram, low(ctx->r4), low(ctx->r5));
    word(rdram, low(ctx->r5), low(ctx->r4));
}
void func_80080980(uint8_t* rdram, recomp_context* ctx) { log_service("new output", rdram, {low(ctx->r4)}); }
SERVICE3(func_800809C4, "new echo mixer")
SERVICE3(func_80080A18, "new voice mixer")
SERVICE2(func_80080A6C, "new resampler")
SERVICE3(func_80080AF4, "new reader")
SERVICE2(func_80080B9C, "new envelope")
SERVICE3(func_80080CE0, "new effect")
SERVICE3(func_800811C0, "set echo mixer")
SERVICE3(func_80081310, "set reader")
SERVICE3(func_80081E60, "set resampler")
SERVICE3(func_80082274, "set envelope")
SERVICE3(func_80082DC0, "set voice mixer")
SERVICE3(func_80082ED0, "set output")
SERVICE3(func_80087324, "set effect")
}

static void settings(uint8_t* rdram, Random& random) {
    for (uint32_t i = 0; i < 0x4c; i += 4) word(rdram, kSynthesizer + i, random.next());
    for (uint32_t i = 0; i < 0x24; i += 4) word(rdram, kSettings + i, random.next());
    word(rdram, kSettings + 4, static_cast<uint32_t>(random.pick({0, 1, 8, 16, random.between(0, 24)})));
    word(rdram, kSettings + 8, static_cast<uint32_t>(random.pick({0, 1, 64, random.between(0, 100)})));
    byte(rdram, kSettings + 0x1c, random.chance(50) ? 0 : random.between(1, 255));
}
static std::vector<uint32_t> build(uint8_t* rdram, Random& random, unsigned) {
    settings(rdram, random);
    return {kSynthesizer, kSettings};
}
static std::vector<uint32_t> effect(uint8_t* rdram, Random& random, unsigned) {
    settings(rdram, random);
    word(rdram, kSynthesizer + 0x34, kBuses);
    word(rdram, kSynthesizer + 0x30, kSettings + 0x100);
    const uint32_t bus = static_cast<uint32_t>(random.between(-3, 3));
    return {kSynthesizer, random.chance(20) ? bus + 0x10000u : bus, kSettings, random.next()};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    int failed = 0;
    failed |= COMPARE_BODY(func_80079E70, base, 2000, build, {});
    failed |= COMPARE_BODY(func_80081120, base, 1000, effect, {}, 1, kInteger);
    return failed;
}
