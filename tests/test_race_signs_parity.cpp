// USA lap counter and road sign parity against the generated ROM oracles.
#include "race_core_parity.h"
#include "retail_course.h"
using namespace parity;

PARITY_BODY(func_80058464);
PARITY_BODY(func_80058530);
PARITY_BODY(func_80058C48);
PARITY_BODY(func_80059564);

extern "C" {
static void text(const char* font, uint8_t* rdram, recomp_context* ctx) {
    record(font, rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)});
}
void func_8004CCB4(uint8_t* rdram, recomp_context* ctx) { text("chrome text", rdram, ctx); }
void func_8004D468(uint8_t* rdram, recomp_context* ctx) { text("small text", rdram, ctx); }
void func_8004DB08(uint8_t* rdram, recomp_context* ctx) {
    record("number", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    word(rdram, 0x801797e0u, reply(0xffffffffu));
}
}

static uint32_t narrow(Random& random, int value) {
    return random.chance(25) ? (random.next() & 0xffff0000u) | (static_cast<uint32_t>(value) & 0xffffu)
                             : static_cast<uint32_t>(value);
}
static uint32_t position(Random& random) {
    return narrow(random, random.chance(80) ? random.between(-60, 340) : static_cast<int>(random.next() >> 16) - 32768);
}

static std::vector<uint32_t> laps(uint8_t* rdram, Random& random, unsigned) {
    half(rdram, 0x800ce78cu, random.between(1, 30));
    word(rdram, 0x8013e73cu, 0x80167000u + random.below(256) * 4);
    return {narrow(random, random.between(-1, 32)), position(random), position(random)};
}

static void sign(uint8_t* rdram, Random& random) {
    word(rdram, 0x800a39ccu, 0x80300000u + random.below(16) * 8);
    for (uint32_t i = 0; i < 20; ++i) word(rdram, 0x80166f00u + i * 4, 0x80165000u + random.below(0x800) * 8);
}
static uint32_t size(Random& random) { return bits(random.chance(50) ? 0.75f : random.range(0.04f, 3.0f)); }

static std::vector<uint32_t> arrow(uint8_t* rdram, Random& random, unsigned) {
    sign(rdram, random);
    return {narrow(random, random.between(0, 5)), position(random), position(random), size(random)};
}
static std::vector<uint32_t> pit_sign(uint8_t* rdram, Random& random, unsigned) {
    sign(rdram, random);
    return {narrow(random, random.between(0, 1)), position(random), position(random), position(random), size(random)};
}

// In a mirrored race each sign is the one of the other side, where that one stands.
static int check_mirrored(const std::vector<uint8_t>& base) {
    const auto drawn = [&](Body body, std::vector<uint32_t> arguments, bool mirrored) {
        std::vector<uint8_t> memory = base;
        Random random{77};
        sign(memory.data(), random);
        course_mirrored = mirrored;
        run(body, memory, arguments, kNoResult);
        course_mirrored = 0;
        return memory;
    };
    for (uint32_t kind = 0; kind < 6; ++kind)
        if (drawn(func_80058C48, {kind, 160, 100, bits(0.75f)}, true) != drawn(func_80058C48, {(kind + 3) % 6, 160, 100, bits(0.75f)}, false) ||
            drawn(func_80058C48, {kind, 160, 100, bits(0.75f)}, true) == drawn(func_80058C48, {kind, 160, 100, bits(0.75f)}, false)) {
            std::cerr << "mirrored curve arrow " << kind << '\n';
            return 1;
        }
    for (uint32_t side = 0; side < 2; ++side)
        if (drawn(func_80059564, {side, 160, 40, 100, bits(0.75f)}, true) != drawn(func_80059564, {1 - side, 160, 40, 100, bits(0.75f)}, false)) {
            std::cerr << "mirrored pit sign " << side << '\n';
            return 1;
        }
    std::cout << "mirrored signs passed\n";
    return 0;
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    // A corner is a halfword plus at most a few hundred quarter pixels, so its
    // conversion never overflows and the second attempt, for 2^31 and more, does not
    // run. Each conversion has a check before the attempt and one after it.
    return COMPARE_BODY(func_80058464, base, 1000, laps, {}) |
           COMPARE_BODY(func_80058530, base, 1000, laps, {}) |
           COMPARE_BODY(func_80058C48, base, 4000, arrow, {
               0x8005857c, 0x800585b0, 0x800585b1, 0x80058624, 0x80058658, 0x80058659,
               0x800587a0, 0x800587d4, 0x800587d5, 0x8005885c, 0x80058890, 0x80058891}) |
           COMPARE_BODY(func_80059564, base, 4000, pit_sign, {
               0x80058e78, 0x80058eac, 0x80058ead, 0x80058f20, 0x80058f54, 0x80058f55}) |
           check_mirrored(base);
}
