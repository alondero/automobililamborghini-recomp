// Synthetic data only. The Python driver supplies the pinned and the patched
// texture hashers. The hash names texture-pack entries, so no value may change.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>
#include <algorithm>
#include <cassert>
#define XXH_STATIC_LINKING_ONLY
#define XXH_IMPLEMENTATION
#include "contrib/xxHash/xxhash.h"
#include "common/rt64_load_types.h"
#include "shared/rt64_f3d_defines.h"
#include "pinned_hasher.h"
#include "common/rt64_tmem_hasher.h"

using Hash = uint64_t (*)(const uint8_t *, const RT64::LoadTile &, uint16_t, uint16_t, uint32_t, uint32_t);

static double milliseconds(Hash volatile hash, const uint8_t *tmem, const RT64::LoadTile &tile) {
    volatile uint64_t sink = 0;
    const auto start = std::chrono::steady_clock::now();
    for (uint32_t i = 0; i < 20000; i++) sink = sink ^ hash(tmem, tile, 64, 32, 2, 5);
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

int main(int argc, char **argv) {
    std::mt19937 random(79);
    std::vector<uint8_t> tmem(4096);
    // How many distinct values the indices take decides which palette entries
    // are hashed: one, a few, most, or all of them.
    const uint32_t masks[] = { 0x00, 0x11, 0x33, 0x77, 0xF0, 0x0F, 0xFF };
    uint64_t cases = 0;
    for (uint32_t sample = 0; sample < 60000; sample++) {
        if (sample % 16 == 0) {
            const uint32_t mask = masks[(sample / 16) % 7];
            for (uint32_t i = 0; i < 2048; i++) tmem[i] = uint8_t(random() & mask);
            for (uint32_t i = 2048; i < 4096; i++) tmem[i] = uint8_t(random());
        }
        RT64::LoadTile tile{};
        tile.siz = random() % 4;
        tile.fmt = random() % 5;
        tile.tmem = random() % 512;
        tile.line = random() % 65;
        tile.palette = random() % 16;
        const uint16_t width = 1 + random() % 129, height = 1 + random() % 65;
        for (uint32_t tlut : { 0U, 2U, 3U }) {
            for (uint32_t version = 1; version <= RT64::TMEMHasher::CurrentHashVersion; version++) {
                if (RT64::TMEMHasher::hash(tmem.data(), tile, width, height, tlut, version) !=
                    RT64::PinnedTMEMHasher::hash(tmem.data(), tile, width, height, tlut, version)) {
                    std::fprintf(stderr, "hash changed: siz %u line %u width %u height %u tlut %u version %u\n",
                                 tile.siz, tile.line, width, height, tlut, version);
                    return 1;
                }
                cases++;
            }
        }
    }
    std::printf("TMEM hash equivalence passed: %llu hashes\n", (unsigned long long)cases);
    if (argc == 2 && std::string(argv[1]) == "--benchmark") {
        for (uint32_t i = 0; i < 2048; i++) tmem[i] = uint8_t(random() & 0x77);
        for (uint8_t siz : { uint8_t(G_IM_SIZ_4b), uint8_t(G_IM_SIZ_8b) }) {
            RT64::LoadTile tile{};
            tile.siz = siz;
            tile.fmt = G_IM_FMT_CI;
            tile.line = siz == G_IM_SIZ_4b ? 4 : 8;
            const double pinned = milliseconds(RT64::PinnedTMEMHasher::hash, tmem.data(), tile);
            const double patched = milliseconds(RT64::TMEMHasher::hash, tmem.data(), tile);
            std::printf("CI%u 64x32, 20000 hashes: pinned %.2f ms, patched %.2f ms\n", 4U << siz, pinned, patched);
        }
    }
    return 0;
}
