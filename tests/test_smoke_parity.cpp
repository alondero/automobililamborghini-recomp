// USA smoke drawing parity against its generated ROM oracle.
#include "emitter_stubs.h"
using namespace parity;

PARITY_BODY(func_8000F068);

constexpr uint32_t kPuffs = 0x800a4860u, kNewest = 0x800b6748u, kImages = 0x8013aeb0u;

extern "C" {
void func_80076024(uint8_t* rdram, recomp_context* ctx) {
    record("rotate", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
    fill_matrix(rdram, low(ctx->r4));
}
void func_80075720(uint8_t* rdram, recomp_context* ctx) { math("square root", rdram, ctx, std::sqrt); }
}

static std::vector<uint32_t> view(uint8_t* rdram, Random& random, unsigned) {
    pattern_tables(rdram);
    const uint32_t list = random.below(3), port = random.between(1, 4);
    half(rdram, 0x800ce6a6, static_cast<int>(port));
    const float turn = random.range(-3.1f, 3.1f);
    const float eye_x = random.range(-9000.0f, 9000.0f), eye_z = random.range(-9000.0f, 9000.0f);
    floating(rdram, 0x80900d00 + port * 4, std::sin(turn));
    floating(rdram, 0x80900c00 + port * 4, std::cos(turn));
    floating(rdram, 0x80900600 + port * 4, eye_x);
    floating(rdram, 0x80900800 + port * 4, eye_z);
    half(rdram, 0x80900e00 + port * 2, random.between(-180, 360));
    word(rdram, 0x800a39cc, 0x80400000u);
    half(rdram, 0x800986b8, random.between(0, 40));
    for (uint32_t image = 0; image < 8; ++image) {
        const uint32_t record = kImages + image * 0x20;
        word(rdram, record, 0x80200000u + image * 0x1000);
        // Every field also has bits that the commands must drop.
        for (uint32_t offset = 4; offset < 0x20; offset += 2) half(rdram, record + offset, static_cast<int>(random.next() & 0xffff));
        half(rdram, record + 4, random.pick({0, 2, 2, 3}));
        half(rdram, record + 0x0a, random.pick({16, 32, 64}));
        half(rdram, record + 0x0c, random.pick({16, 32, 64}));
        half(rdram, record + 0x0e, random.pick({255, 2046, 2047, 2048, 4095}));
    }
    std::array<uint32_t, 30> order;
    for (uint32_t i = 0; i < 30; ++i) order[i] = i;
    for (uint32_t i = 0; i < 29; ++i) std::swap(order[i], order[i + random.below(30 - i)]);
    const uint32_t length = random.below(12);
    half(rdram, kNewest + list * 2, length ? static_cast<int>(order[0]) : -1);
    for (uint32_t i = 0; i < length; ++i) {
        const uint32_t puff = kPuffs + list * 0x780 + order[i] * 0x40;
        half(rdram, puff + 4, i + 1 < length ? static_cast<int>(order[i + 1]) : -1);
        half(rdram, puff + 0x0a, random.chance(5) ? -1 : random.between(0, 30));
        half(rdram, puff + 0x12, random.pick({0, 1, 1, 1, 5, 7}));
        word(rdram, puff + 0x18, 0x80300000u + random.below(16) * 32);
        const float away = random.range(-1500.0f, 7000.0f), side = random.range(-3000.0f, 3000.0f);
        word(rdram, puff + 0x1c, static_cast<uint32_t>(static_cast<int32_t>(eye_x + away * std::sin(turn) + side * std::cos(turn))));
        word(rdram, puff + 0x20, static_cast<uint32_t>(random.between(-500, 500)));
        word(rdram, puff + 0x24, static_cast<uint32_t>(static_cast<int32_t>(eye_z + away * std::cos(turn) - side * std::sin(turn))));
        for (uint32_t axis = 0; axis < 3; ++axis) floating(rdram, puff + 0x34 + axis * 4, random.range(10.0f, 250.0f));
    }
    return {(random.next() << 16) | list};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_8000F068, base, 6000, view, {
        // An empty list, tested again before the first puff.
        0x8000e6d5});
}
