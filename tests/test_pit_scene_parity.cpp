// USA pit scene parity against generated ROM oracles.
#include "emitter_stubs.h"
using namespace parity;

PARITY_BODY(func_8006CA74);
PARITY_BODY(func_8006CEC8);
PARITY_BODY(func_8006DA84);
PARITY_BODY(func_8006E630);
PARITY_BODY(func_8006E968);
PARITY_BODY(func_80070FF8);
PARITY_BODY(func_80071148);
PARITY_BODY(func_800716B8);
PARITY_BODY(func_80072EF8);

constexpr uint32_t kCursor = 0x800a39ccu, kCount = 0x800986b8u;

// Drawing appends commands and may use matrices, by an amount that varies.
static void drawn(uint8_t* rdram) {
    word(rdram, kCursor, static_cast<uint32_t>(get_word(rdram, kCursor)) + 8 * reply(5));
    half(rdram, kCount, get_half(rdram, kCount) + static_cast<int>(reply(3)));
}
static void station(const char* name, uint8_t* rdram, recomp_context* ctx) {
    record(name, rdram, {low(ctx->r4), low(ctx->r5), static_cast<uint32_t>(get_word(rdram, kCursor))});
    drawn(rdram);
}
extern "C" {
void func_80071A10(uint8_t* rdram, recomp_context* ctx) {
    record("figure", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10),
        stacked(rdram, ctx, 0x14), stacked(rdram, ctx, 0x18), stacked(rdram, ctx, 0x1c), stacked(rdram, ctx, 0x20),
        static_cast<uint32_t>(get_word(rdram, kCursor))});
    drawn(rdram);
}
void func_8006B470(uint8_t* rdram, recomp_context* ctx) {
    record("pit stop", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10),
        static_cast<uint32_t>(get_word(rdram, 0x80229c9cu)), static_cast<uint32_t>(get_word(rdram, 0x8020fbccu))});
    // The pad is read again after the update.
    for (uint32_t i = 0; i < 4; ++i)
        if (reply(4) == 0) half(rdram, 0x800a39e0u + i * 6, static_cast<int>(reply(0x10000)) ^ static_cast<int>(i));
}
void func_8006D6C0(uint8_t* rdram, recomp_context* ctx) { station("station 2", rdram, ctx); }
void func_8006D8A4(uint8_t* rdram, recomp_context* ctx) { station("station 1", rdram, ctx); }
void func_8006E26C(uint8_t* rdram, recomp_context* ctx) { station("station 3", rdram, ctx); }
void func_8006E450(uint8_t* rdram, recomp_context* ctx) { station("station 4", rdram, ctx); }
}

static void world(uint8_t* rdram, Random& random) {
    word(rdram, kCursor, 0x80700000u);
    half(rdram, kCount, random.between(0, 200));
    for (uint32_t i = 0; i < 12; ++i) floating(rdram, 0x8020fbecu + i * 4, random.range(-500, 500));
    for (uint32_t i = 0; i < 0x20; i += 4) word(rdram, 0x800a39e0u + i, random.next());
    for (uint32_t i = 0; i < 8; i += 4) word(rdram, 0x80229c9cu + i, random.next());
    word(rdram, 0x8020fbccu, random.next());
    half(rdram, 0x800ce808u, random.chance(30) ? random.pick({1, -1, 256}) : 0);
    half(rdram, 0x800ce6a4u, random.chance(50) ? 1 : random.pick({0, 2, 3, 4, 257, -1}));
    half(rdram, 0x8008c184u, random.pick({0, 1, 1, 2, -1}));
}
static uint32_t frame(Random& random) {
    return random.chance(90) ? random.below(2) : static_cast<uint32_t>(random.pick({-1, 2, 255, 0x10001}));
}
// Only the low byte of the player counts.
static uint32_t player(Random& random) {
    return (random.next() & 0xffffff00u) | (random.chance(90) ? random.below(2) : random.pick({2, 3, 127, 128, 255}));
}
static std::vector<uint32_t> figures(uint8_t* rdram, Random& random, unsigned) {
    world(rdram, random);
    const uint32_t f = frame(random);
    return {f, player(random)};
}
static std::vector<uint32_t> pit(uint8_t* rdram, Random& random, unsigned) {
    world(rdram, random);
    const uint32_t f = frame(random);
    return {f, (random.next() & 0xffffff00u) | random.below(4)};
}
static std::vector<uint32_t> crew(uint8_t* rdram, Random& random, unsigned) {
    world(rdram, random);
    const uint32_t f = frame(random), side = static_cast<uint32_t>(random.pick({0, 0, 1, 1, -1, 0x100, 0x10000}));
    return {f, side, player(random)};
}
static std::vector<uint32_t> scene(uint8_t* rdram, Random& random, unsigned) {
    world(rdram, random);
    // The matrix slot holds leftovers, which must all be replaced.
    for (uint32_t i = 0; i < 0x4000; i += 4) word(rdram, 0x800a6738u + i, random.next());
    const auto place = [&] { return random.range(-30000, 30000); };
    float_arguments = {place(), place()};
    const float turn = random.range(-3.2f, 3.2f);
    float sine = std::sin(turn), cosine = std::cos(turn);
    if (random.chance(20)) { sine = static_cast<float>(random.pick({0, 1, -1})); cosine = static_cast<float>(random.pick({0, 1, -1})); }
    if (random.chance(10)) { sine = random.range(-40000, 40000); cosine = random.range(-40000, 40000); }
    const uint32_t z = bits(place()), port = (random.next() & 0xffffff00u) | random.below(4);
    return {0, 0, z, bits(sine), bits(cosine), port};
}

static void matrix(uint8_t* rdram, uint32_t to, Random& random) {
    const unsigned kind = random.below(4);
    for (uint32_t i = 0; i < 16; ++i) {
        const uint32_t fixed = kind == 0 ? random.next()
            : static_cast<uint32_t>(static_cast<int32_t>(random.range(-1, 1) * (kind == 1 ? 65536.0f : 65536.0f * 300)))
              + (kind == 3 && i % 5 == 0 ? 0x10000u : 0);
        half(rdram, to + i * 2, static_cast<int>(fixed >> 16));
        half(rdram, to + 32 + i * 2, static_cast<int>(fixed & 0xffff));
    }
}
static std::vector<uint32_t> product(uint8_t* rdram, Random& random, unsigned index) {
    const uint32_t turn = 0x80700000u, pose = 0x80700100u, other = 0x80700200u;
    matrix(rdram, turn, random);
    matrix(rdram, pose, random);
    matrix(rdram, other, random);
    return {turn, pose, index % 3 == 0 ? other : index % 3 == 1 ? pose : turn};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_8006CA74, base, 1000, figures, {}) ||
           COMPARE_BODY(func_8006CEC8, base, 1000, crew, {}) ||
           COMPARE_BODY(func_8006DA84, base, 1000, crew, {}) ||
           COMPARE_BODY(func_8006E630, base, 1000, figures, {}) ||
           COMPARE_BODY(func_8006E968, base, 1000, figures, {}) ||
           COMPARE_BODY(func_80070FF8, base, 1000, figures, {}) ||
           COMPARE_BODY(func_800716B8, base, 2000, pit, {}) ||
           COMPARE_BODY(func_80071148, base, 2000, scene, {}) ||
           COMPARE_BODY(func_80072EF8, base, 4000, product, {0x80072a11u, 0x80072dadu});
}
