// USA pit scene helper parity against generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_8006D6C0);
PARITY_BODY(func_8006D8A4);
PARITY_BODY(func_8006E26C);
PARITY_BODY(func_8006E450);
PARITY_BODY(func_80070E48);

static void station(const char* name, uint8_t* rdram, recomp_context* ctx) {
    record(name, rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    // The drawn wheel appends commands of its own.
    word(rdram, 0x800a39ccu, static_cast<uint32_t>(get_word(rdram, 0x800a39ccu)) + 8 * reply(5));
}
extern "C" {
void func_80075278(uint8_t* rdram, recomp_context* ctx) {
    record("translate", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)});
}
void func_80076024(uint8_t* rdram, recomp_context* ctx) {
    record("rotate", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
}
void func_8006CEC8(uint8_t* rdram, recomp_context* ctx) { station("front station", rdram, ctx); }
void func_8006DA84(uint8_t* rdram, recomp_context* ctx) { station("rear station", rdram, ctx); }
}

static std::vector<uint32_t> pits(uint8_t* rdram, Random& random, unsigned) {
    pattern_tables(rdram);
    const uint32_t port = random.below(4), car = random.below(kVehicleCount);
    half(rdram, kBodyMap + (port + 1) * 2, static_cast<int>(car));
    half(rdram, vehicle(car) + 0x12, random.between(0, 7));
    half(rdram, 0x800986b8u, random.between(0, 200));
    word(rdram, 0x800a39ccu, 0x80700000u);
    return {random.next(), (random.next() & 0xffffff00u) | port};
}
static std::vector<uint32_t> display(uint8_t* rdram, Random& random, unsigned) {
    pattern_tables(rdram);
    const uint32_t channel = static_cast<uint32_t>(random.between(1, 4));
    half(rdram, 0x800ce6aau, static_cast<int>(channel));
    floating(rdram, racer(channel) + 0x58, random.range(0, 100));
    word(rdram, 0x801e9eb4u, random.chance(30) ? 0x80000000u | random.next()
                                               : static_cast<uint32_t>(random.between(1, 120)));
    for (uint32_t i = 0; i < 32; ++i) word(rdram, 0x8020fc1cu + i * 4, 0x80700000u + i * 0x40 + random.below(16));
    return {(random.next() & 0xffffff00u) | random.below(2)};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_8006D6C0, base, 500, pits, {}) ||
           COMPARE_BODY(func_8006D8A4, base, 500, pits, {}) ||
           COMPARE_BODY(func_8006E26C, base, 500, pits, {}) ||
           COMPARE_BODY(func_8006E450, base, 500, pits, {}) ||
           COMPARE_BODY(func_80070E48, base, 1000, display, {});
}
