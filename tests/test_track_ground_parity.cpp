// USA collision surface query parity against generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_80010ED4);
PARITY_BODY(func_80014100);
PARITY_BODY(func_80014390);
PARITY_BODY(func_8005A7B0);

// The oracle asks the host directly, the guest through its bridge. Both must
// ask for the same row and axis in the same order. Results exceed 16 bits.
extern "C" int32_t lambo_wdc_row_residual(uint8_t* rdram, uint32_t row, unsigned axis) {
    record("row residual", rdram, {row, axis});
    return reply(3) ? 0 : static_cast<int32_t>(reply(160000)) - 80000;
}
extern "C" {
void lambo_scene_row_residual(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = static_cast<gpr>(lambo_wdc_row_residual(rdram, low(ctx->r4), low(ctx->r5)));
}
void func_80014AC0(uint8_t* rdram, recomp_context* ctx) {
    record("outside edge", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    ctx->r2 = reply(100) < 30;
}
void func_80075720(uint8_t* rdram, recomp_context* ctx) { math("root", rdram, ctx, std::sqrt); }
}

constexpr uint32_t kVertices = 0x80600000u, kSectors = 0x80610000u, kRows = 0x80620000u;
constexpr int kVertexCount = 512, kSectorCount = 64, kRowCount = 32;

static int now_sector;

static void track(uint8_t* rdram, Random& random) {
    pattern_tables(rdram);
    word(rdram, 0x800bf1c0u, kVertices);
    word(rdram, 0x800bf1c4u, kSectors);
    word(rdram, 0x800bf1d0u, random.next());
    for (int i = 0; i < kVertexCount; ++i) {
        const uint32_t v = kVertices + static_cast<uint32_t>(i) * 16;
        for (uint32_t axis = 0; axis < 3; ++axis) half(rdram, v + axis * 2, random.between(-9000, 9000));
        for (uint32_t color = 12; color < 15; ++color)
            byte(rdram, v + color, random.chance(20) ? 255 : random.between(0, 255));
    }
    for (int i = 0; i < kSectorCount; ++i) {
        const uint32_t s = kSectors + static_cast<uint32_t>(i) * 16;
        const int first = random.between(0, kVertexCount - 9);
        half(rdram, s, first);
        half(rdram, s + 2, first + random.between(1, 4));
        half(rdram, s + 4, first + random.between(5, 8));
        for (uint32_t edge = 6; edge < 12; edge += 2)
            half(rdram, s + edge, random.chance(20) ? -1 : random.between(0, kSectorCount - 1));
        half(rdram, s + 12, random.between(0, kRowCount - 1));
    }
    for (int i = 0; i < kRowCount; ++i) {
        half(rdram, kRows + static_cast<uint32_t>(i) * 64 + 16, random.between(-32768, 32767));
        half(rdram, kRows + static_cast<uint32_t>(i) * 64 + 18, random.between(-32768, 32767));
    }
    const uint32_t object = random.below(kVehicleCount);
    half(rdram, 0x800ce67cu, static_cast<int>(object));
    word(rdram, vehicle(object) + 8, kRows);
    floating(rdram, vehicle(object) + 0x18, random.range(-300, 300));
    const uint32_t channel = static_cast<uint32_t>(random.between(1, 16));
    half(rdram, 0x800ce6aau, static_cast<int>(channel));
    now_sector = random.between(0, kSectorCount - 1);
    half(rdram, racer(channel) + 0x24, now_sector);
    const uint32_t car = random.below(kVehicleCount);
    half(rdram, kBodyMap + channel * 2, static_cast<int>(car));
    for (uint32_t offset : {0x14u, 0x1cu}) floating(rdram, vehicle(car) + offset, random.range(-40000, 40000));
    floating(rdram, 0x8009884cu, random.range(-40000, 40000));
    floating(rdram, 0x800988d8u, random.range(-40000, 40000));
}
static uint32_t noisy(Random& random, int value) {
    return (random.next() & 0xffff0000u) | (static_cast<uint32_t>(value) & 0xffffu);
}

static std::vector<uint32_t> brightness(uint8_t* rdram, Random& random, unsigned) {
    track(rdram, random);
    return {noisy(random, get_half(rdram, 0x800ce6aau))};
}
static std::vector<uint32_t> follow(uint8_t* rdram, Random& random, unsigned) {
    track(rdram, random);
    return {random.next(), noisy(random, now_sector), bits(random.range(-40000, 40000)),
            bits(random.range(-40000, 40000))};
}
static std::vector<uint32_t> height(uint8_t* rdram, Random& random, unsigned) {
    track(rdram, random);
    return {};
}
static std::vector<uint32_t> wall(uint8_t* rdram, Random& random, unsigned) {
    track(rdram, random);
    return {noisy(random, now_sector)};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80010ED4, base, 6000, brightness, {}) ||
           COMPARE_BODY(func_80014100, base, 6000, follow, {}, 1, true) ||
           COMPARE_BODY(func_80014390, base, 6000, height, {}) ||
           COMPARE_BODY(func_8005A7B0, base, 6000, wall, {}, 1, true);
}
