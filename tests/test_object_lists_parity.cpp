// USA object, part and matrix-block pool parity against generated ROM oracles.
#include "race_seam_stubs.h"
#include "retail_course.h"
using namespace parity;

PARITY_BODY(func_80011710);
PARITY_BODY(func_80011ADC);
PARITY_BODY(func_80012E7C);
PARITY_BODY(func_800131A8);
PARITY_BODY(func_80013328);

extern "C" {
void lambo_field_grid_begin(uint8_t*) {}
void lambo_field_grid_end(uint8_t*) {}
int lambo_field_start_record(uint8_t*, int, int authored) { return authored; }
void func_80011F70(uint8_t* rdram, recomp_context* ctx) {
    std::vector<uint32_t> arguments = {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)};
    for (int offset = 0x10; offset < 0x30; offset += 4) arguments.push_back(stacked(rdram, ctx, offset));
    record("spawn", rdram, arguments);
    ctx->r2 = static_cast<gpr>(reply(64));
}
void func_80075730(uint8_t* rdram, recomp_context* ctx) { math("sine", rdram, ctx, std::sin); }
void func_800758F0(uint8_t* rdram, recomp_context* ctx) { math("cosine", rdram, ctx, std::cos); }
}

constexpr uint32_t kBlocks = 0x8091c000u;
static uint32_t part(int index) { return kParts + static_cast<uint32_t>(index) * 0x40; }

static uint32_t noisy(Random& random, int value) {  // only the low halfword is the argument
    return (random.next() & 0xffff0000u) | (static_cast<uint32_t>(value) & 0xffffu);
}

// Lists with any link values: every body follows each link once, except the
// part chain, which must end.
static void pools(uint8_t* rdram, Random& random) {
    pattern_tables(rdram);
    for (int i = 0; i < 64; ++i) {
        const uint32_t v = vehicle(static_cast<uint32_t>(i));
        half(rdram, v, static_cast<int>(random.next() & 0xffff));
        half(rdram, v + 2, random.chance(15) ? -1 : random.between(0, 40));
        half(rdram, v + 4, random.chance(35) ? -1 : random.between(0, 63));
        half(rdram, v + 6, random.chance(35) ? -1 : random.between(0, 63));
        half(rdram, v + 0xc, random.between(0, 31));
    }
    for (int i = 0; i < 128; ++i) {
        for (uint32_t j = 0; j < 0x40; j += 4) word(rdram, part(i) + j, random.next());
        half(rdram, part(i) + 2, i > 100 || random.chance(20) ? -1 : i + random.between(1, 20));
        half(rdram, part(i) + 4, random.chance(35) ? -1 : random.between(0, 127));
        half(rdram, part(i) + 6, random.chance(35) ? -1 : random.between(0, 127));
    }
    for (uint32_t i = 0; i < 32; ++i) word(rdram, kBlocks + i * 8 + 4, random.next());
    half(rdram, 0x800a5ee0, random.between(-1, 63));
    half(rdram, 0x800a5ee2, random.between(-1, 63));
    half(rdram, 0x800a6728, random.between(0, 63));
    half(rdram, 0x800a672a, random.between(0, 63));
    half(rdram, 0x800a672c, random.chance(30) ? -1 : random.between(0, 127));
    half(rdram, 0x800a672e, random.between(0, 127));
    half(rdram, 0x800a6730, random.pick({0, 1, 2, 127}));
    half(rdram, 0x800b9810, random.between(0, 31));
    half(rdram, 0x800b9812, random.between(0, 31));
}

static std::vector<uint32_t> free_object(uint8_t* rdram, Random& random, unsigned) {
    pools(rdram, random);
    return {noisy(random, random.between(0, 63))};
}
static std::vector<uint32_t> add_part(uint8_t* rdram, Random& random, unsigned) {
    pools(rdram, random);
    std::vector<uint32_t> arguments = {random.next(), noisy(random, random.between(0, 127))};
    while (arguments.size() < 17) arguments.push_back(random.next());
    return arguments;
}
static std::vector<uint32_t> free_part(uint8_t* rdram, Random& random, unsigned) {
    pools(rdram, random);
    return {noisy(random, random.between(0, 127))};
}
static std::vector<uint32_t> spawn_car(uint8_t* rdram, Random& random, unsigned) {
    pools(rdram, random);
    std::vector<uint32_t> arguments;
    while (arguments.size() < 6) arguments.push_back(random.next());
    for (int i = 0; i < 3; ++i) arguments.push_back(bits(random.range(-90000, 90000)));
    for (int i = 0; i < 3; ++i) arguments.push_back(static_cast<uint32_t>(random.between(-720, 720)));
    arguments.push_back(bits(random.range(-7, 7)));
    return arguments;
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80011710, base, 64, free_part, {}) ||
           COMPARE_BODY(func_80011ADC, base, 6000, free_object, {}) ||
           COMPARE_BODY(func_80012E7C, base, 4000, add_part, {}, 1, true) ||
           COMPARE_BODY(func_800131A8, base, 4000, free_part, {}) ||
           COMPARE_BODY(func_80013328, base, 2000, spawn_car, {}, 1, true);
}
