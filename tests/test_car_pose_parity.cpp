// USA car axis and ground pose parity against generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_80037780);
PARITY_BODY(func_80037BC0);

extern "C" {
void func_80075720(uint8_t* rdram, recomp_context* ctx) { math("root", rdram, ctx, std::sqrt); }
void func_80075730(uint8_t* rdram, recomp_context* ctx) { math("sine", rdram, ctx, std::sin); }
void func_800758F0(uint8_t* rdram, recomp_context* ctx) { math("cosine", rdram, ctx, std::cos); }
}

static std::vector<uint32_t> pose(uint8_t* rdram, Random& random, unsigned) {
    pattern_tables(rdram);
    const uint32_t index = random.below(64), v = vehicle(index);
    half(rdram, v + 0x10, static_cast<int>(random.next() & 0xffff));
    for (uint32_t offset = 0x20; offset < 0x50; offset += 4) floating(rdram, v + offset, random.range(-1, 1));
    for (uint32_t offset = 0x20; offset < 0x2c; offset += 4)
        if (random.chance(35)) floating(rdram, v + offset, random.chance(50) ? 0.0f : -0.0f);
    for (uint32_t offset = 0x50; offset < 0x56; offset += 2) half(rdram, v + offset, random.between(-32768, 32767));
    for (uint32_t a : {0x8009884cu, 0x80098890u, 0x800988d8u}) floating(rdram, a, random.range(-9000, 9000));
    return {(random.next() & 0xffff0000u) | index};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80037780, base, 8000, pose, {}) ||
           COMPARE_BODY(func_80037BC0, base, 8000, pose, {});
}
