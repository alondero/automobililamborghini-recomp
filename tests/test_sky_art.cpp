// The colours of the circuit's sky and of the evening that is made from it.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "lambo_sky_art.h"
#include "lambo_sky_panorama.h"
#include "lambo_track.h"
#include "recomp.h"

using lambo::sky::Color;

namespace {
void require(bool condition, const char* what) {
    if (condition) return;
    std::fprintf(stderr, "FAIL %s\n", what);
    std::exit(1);
}
std::size_t heap = 0x1000000;
int allocations = 0;
}
namespace recomp {
void* alloc(std::uint8_t* rdram, std::size_t size) {
    auto* result = rdram + heap;
    heap += size;
    ++allocations;
    return result;
}
}

int main() {
    std::vector<std::uint8_t> memory(0x1800000);
    std::uint8_t* rdram = memory.data();
    const auto half = [&](std::uint32_t address) -> std::int16_t& { return MEM_H(0, std::int32_t(address)); };
    const auto word = [&](std::uint32_t address) -> std::int32_t& { return MEM_W(0, std::int32_t(address)); };
    constexpr std::uint32_t kHeader = 0x80200000u;
    // Red counts the lines of the whole picture from its bottom, by twos, and green its columns.
    // The corners are the cartridge's own: 47 lines to a row of 96 units, and clamped beyond.
    for (int row = 0; row < 2; ++row) {
        half(0x80089054u + std::uint32_t(row) * 2) = std::int16_t(row ? 0xAA : 0x55);
        for (int bank = 0; bank < 2; ++bank) for (int v = 0; v < 4; ++v) {
            const std::uint32_t at = (bank ? 0x8011F5D0u : 0x8011F450u) + std::uint32_t(row * 192 + 64 + v * 16);
            const bool right = v == 0 || v == 3;
            half(at + 2) = std::int16_t(128 - row * 96 - (v >= 2 ? 96 : 0));
            half(at + 8) = std::int16_t(right != bool(bank) ? 2015 : 0);
            half(at + 10) = std::int16_t(row ? (v < 2 ? 991 : -512) : (v < 2 ? 1503 : 0));
        }
        for (int tile = 0; tile < 8; ++tile) {
            const std::uint32_t image = 0x80300000u + std::uint32_t(row * 8 + tile) * 0x1000u;
            word(kHeader + std::uint32_t(offsetof(LamboTrackHeader, sky_textures)) + std::uint32_t(row * 8 + tile) * 4) = std::int32_t(image);
            const bool mirrored = ((row ? 0xAA : 0x55) >> tile) & 1;
            for (int y = 0; y < 32; ++y) for (int x = 0; x < 64; ++x)
                half(image + std::uint32_t(y * 64 + x) * 2) = std::int16_t((((row ? 0 : 32) + y) / 2) << 11 | (((mirrored ? 63 - x : x) / 2) << 6) | 1);
        }
    }
    // Every height of the artwork, across the seam between its two rows at 32.
    for (double height = 126; height > -62; height -= 3) for (double units : {5.0, 130.0, 700.0, 1010.0}) {
        const Color color = lambo::sky::circuit_color(rdram, kHeader, 0, units, height);
        require(std::abs(color[0] * 31 - std::clamp((height < 32 ? 31 : 32) + (height - 32) * 47 / 96, 0.0, 63.0) / 2) < 1.1, "a height shows its own line of the artwork");
        require(std::abs(color[1] * 31 - std::fmod(units, 128) / 4) < 1.6, "and a bearing its own column");
    }

    // The evening is warm at the horizon, warmest at the sun, and shows the clouds.
    const Color blue{0.35f, 0.5f, 0.85f}, white{0.95f, 0.95f, 0.95f};
    const auto evening = [&](const Color& art, double units, double height) { return lambo::sky::evening_color(art, units, height, 300); };
    const Color low = evening(blue, 800, 6), high = evening(blue, 800, 120), sun = evening(blue, 300, 14), cloud = evening(white, 340, 60), clear = evening(blue, 340, 60);
    require(low[0] > low[1] && low[1] > low[2] && low[0] / low[2] > 1.6f, "the horizon is warm");
    require(high[2] > high[1] && high[0] / high[2] < low[0] / low[2], "the top is cool");
    require(sun[0] > 0.98f && sun[1] > 0.9f, "the sun is bright");
    require(cloud[0] > clear[0], "clouds catch the light");
    for (double units = 0; units < 1024; units += 7) for (double height = -64; height <= 128; height += 5)
        for (const Color& art : {blue, white, Color{0, 0, 0}, Color{1, 1, 1}})
            for (float c : evening(art, units, height)) require(c >= 0 && c <= 1, "colours stay in range");
    for (double height : {-40.0, 0.0, 30.0, 100.0})
        for (int c = 0; c < 3; ++c)
            require(std::abs(evening(blue, 0.01, height)[std::size_t(c)] - evening(blue, 1023.99, height)[std::size_t(c)]) < 0.01f, "the ring closes");

    // Tiles are written once and meet their neighbours, here over a plain sky.
    for (std::uint32_t at = 0x80300000u; at < 0x80310000u; at += 2) half(at) = std::int16_t(11 << 11 | 15 << 6 | 26 << 1 | 1);
    half(0x800A2FB8) = 90; // the sun's heading
    const std::uint32_t left = lambo::sky::sunset_tile(rdram, 47, 4, 0, kHeader), right = lambo::sky::sunset_tile(rdram, 48, 4, 0, kHeader);
    require(left && right && allocations == 2 && lambo::sky::sunset_tile(rdram, 47, 4, 0, kHeader) == left && allocations == 2, "a tile is made once");
    const auto channel = [&](std::uint32_t tile, int x, int y, int c) { return int(std::uint32_t(word(tile + std::uint32_t(y * 32 + x) * 4)) >> (24 - 8 * c) & 255); };
    for (int y = 0; y < 32; ++y) for (int c = 0; c < 3; ++c)
        require(std::abs(channel(left, 31, y, c) - channel(right, 0, y, c)) < 12, "neighbouring tiles meet");
    // 90 degrees is a quarter turn against the units: 768 of 1024, the edge of these two tiles.
    int brightest = 0, where = 0;
    for (int x = 0; x < 64; ++x) for (int y = 0; y < 32; ++y) {
        const int value = channel(x < 32 ? left : right, x % 32, y, 2);
        if (value > brightest) { brightest = value; where = x; }
    }
    require(brightest > 180 && where > 16 && where < 48, "the sun is painted where the game has it");
    // Another race can have the sun elsewhere, another course in the same place, or its own artwork.
    const auto pixels = [&](std::uint32_t tile) { std::vector<std::int32_t> out(1024); for (std::uint32_t i = 0; i < 1024; ++i) out[i] = word(tile + i * 4); return out; };
    const auto at_90 = pixels(left);
    const auto again = [&](std::uint32_t header) { require(lambo::sky::sunset_tile(rdram, 47, 4, 0, header) == left && allocations == 2, "it keeps its memory"); return pixels(left); };
    half(0x800A2FB8) = 270;
    const auto at_270 = again(kHeader);
    require(at_270 != at_90, "the sun moves with the race");
    half(0x800A2FB8) = 90;
    require(again(kHeader) == at_90, "and back");
    constexpr std::uint32_t kOther = 0x80210000u, kArt = 0x80320000u;
    for (std::uint32_t i = 0; i < 16; ++i) word(kOther + std::uint32_t(offsetof(LamboTrackHeader, sky_textures)) + i * 4) = std::int32_t(kArt + i * 0x1000u);
    for (std::uint32_t at = kArt; at < kArt + 0x10000u; at += 2) half(at) = std::int16_t(0xFFFF);
    const auto cloudy = again(kOther);
    require(cloudy != at_90, "another course has its own clouds");
    for (std::uint32_t at = kArt; at < kArt + 0x10000u; at += 2) half(at) = std::int16_t(2 << 11 | 3 << 6 | 4 << 1 | 1);
    require(again(kOther) != cloudy, "also when its artwork is loaded in the same place");
    for (int bad : {-1, 64}) require(lambo::sky::sunset_tile(rdram, bad, 0, 0, kHeader) == 0, "no tile outside the ring");
    require(lambo::sky::sunset_tile(rdram, 0, 0, 6, kHeader) == 0, "no tile for an unknown circuit");
    std::puts("PASS sky art");
}
