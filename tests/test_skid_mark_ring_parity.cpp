// USA skid mark storage parity against its generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_80015044);
PARITY_BODY(func_80015E90);
PARITY_BODY(func_800161AC);

constexpr uint32_t kMarks = 0x800bb080u, kNewest = 0x800bf080u, kFree = 0x800bf0a0u;
constexpr uint32_t kTrails = 16, kPieces = 16;
static uint32_t piece(uint32_t trail, int index) { return kMarks + trail * 0x400 + static_cast<uint32_t>(index * 0x40); }

static std::vector<uint32_t> trails(uint8_t* rdram, Random& random, unsigned index) {
    for (uint32_t at = kMarks - 0x40; at < 0x800bf1c0u; at += 4)
        word(rdram, at, at >= 0x800bf0e0u && at < 0x800bf1a0u ? bits(random.range(-20000.0f, 20000.0f)) : random.next());
    // Each trail: used pieces from the newest to the oldest, then the free ones.
    for (uint32_t trail = 0; trail < kTrails; ++trail) {
        int order[kPieces];
        for (int i = 0; i < 16; ++i) order[i] = i;
        for (int i = 15; i > 0; --i) std::swap(order[i], order[random.below(static_cast<unsigned>(i + 1))]);
        const int used = random.pick({0, 1, 2, 15, 16, 16, 16, random.between(0, 16)});
        half(rdram, kNewest + trail * 2, used ? order[0] : -1);
        half(rdram, kFree + trail * 2, used < 16 ? order[used] : -1);
        // One piece with none free cannot come from the 16, but the original handles it.
        if (used == 1 && random.chance(50)) half(rdram, kFree + trail * 2, -1);
        for (int i = 0; i < 16; ++i) {
            const bool first = i == 0 || i == used, last = i == 15 || i == used - 1;
            half(rdram, piece(trail, order[i]), first ? -1 : order[i - 1]);
            half(rdram, piece(trail, order[i]) + 2, last ? -1 : order[i + 1]);
        }
    }
    half(rdram, 0x8009869c, static_cast<int>(index % kTrails));
    half(rdram, 0x800986a4, random.between(0, 15));
    for (const uint32_t at : {0x800986a0u, 0x800986a8u, 0x800986d8u, 0x800986e8u, 0x800986f8u})
        half(rdram, at, random.between(-3, 20));
    const float turn = random.range(0.0f, 6.2831853f);
    floating(rdram, 0x800ce7c0, std::sin(turn));
    floating(rdram, 0x800ce7c8, std::cos(turn));
    for (const uint32_t at : {0x80098e58u, 0x80098e98u, 0x80098ec0u}) word(rdram, at, random.next());
    return {};
}
static std::vector<uint32_t> vertices(uint8_t* rdram, Random& random, unsigned index) {
    for (uint32_t at = 0x801675c0u; at < 0x8016f5e0u; at += 4) word(rdram, at, random.next());
    return trails(rdram, random, index);
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80015044, base, 200, vertices, {}) |
           COMPARE_BODY(func_80015E90, base, 4000, trails, {}) |
           COMPARE_BODY(func_800161AC, base, 3000, trails, {});
}
