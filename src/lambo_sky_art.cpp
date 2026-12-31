#include "lambo_sky_art.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "lambo_sky_panorama.h"
#include "lambo_track.h"
#include "lambo_weather.h"
#include "librecomp/addresses.hpp"
#include "recomp.h"

namespace lambo::sky {
namespace {
constexpr double kUnits = kSkyTiles * kSkyTileUnits, kTop = 128, kBottom = -64;

gpr at(std::uint32_t address) { return static_cast<gpr>(static_cast<std::int32_t>(address)); }
int half(std::uint8_t* rdram, std::uint32_t address) { return MEM_H(0, at(address)); }

Color from_5551(unsigned value) {
    return {float(value >> 11 & 31) / 31.0f, float(value >> 6 & 31) / 31.0f, float(value >> 1 & 31) / 31.0f};
}
Color mix(const Color& a, const Color& b, double share) {
    Color out;
    for (std::size_t c = 0; c < 3; ++c) out[c] = a[c] + (b[c] - a[c]) * float(share);
    return out;
}
double smooth(double value, double from, double to) {
    const double t = std::clamp((value - from) / (to - from), 0.0, 1.0);
    return t * t * (3 - 2 * t);
}
double wrap(double units) { return units - kUnits * std::floor(units / kUnits); }

// Colours of a clear evening sky by height.
Color clear_evening(double up) {
    constexpr struct { double up; Color color; } kStops[] = {
        {0.00, {1.00f, 0.66f, 0.34f}}, {0.14, {0.98f, 0.52f, 0.31f}}, {0.34, {0.76f, 0.38f, 0.38f}},
        {0.62, {0.42f, 0.29f, 0.43f}}, {1.00, {0.20f, 0.19f, 0.36f}}};
    for (std::size_t i = 1; i < std::size(kStops); ++i)
        if (up <= kStops[i].up)
            return mix(kStops[i - 1].color, kStops[i].color, (up - kStops[i - 1].up) / (kStops[i].up - kStops[i - 1].up));
    return kStops[std::size(kStops) - 1].color;
}
} // namespace

std::uint32_t texture_of(std::uint8_t* rdram, std::uint32_t header, int row, int tile) {
    const std::uint32_t image = std::uint32_t(MEM_W(0, at(header + std::uint32_t(offsetof(LamboTrackHeader, sky_textures)) +
                                                          std::uint32_t(row * LAMBO_SKY_TILES + tile) * 4)));
    return image >= 0x80000000u && image <= 0x80800000u - 4096u ? image : 0;
}

// The same tiles, corners and mirroring as in lambo_sky_widescreen.cpp.
Color circuit_color(std::uint8_t* rdram, std::uint32_t header, int track, double units, double height) {
    const int tile = std::clamp(int(units / kSkyTileUnits), 0, kSkyTiles - 1);
    const int row = height >= 32.0 ? 0 : 1;
    const std::uint32_t image = texture_of(rdram, header, row, tile);
    if (!image) return {0.5f, 0.6f, 0.7f};
    const bool mirrored = half(rdram, 0x80089054u + std::uint32_t(track * 4 + row * 2)) & (1 << tile);
    const std::uint32_t corners = (mirrored ? 0x8011F5D0u : 0x8011F450u) + std::uint32_t(row) * 192 + 64;
    const auto corner = [&](int vertex, int offset) { return double(half(rdram, corners + std::uint32_t(vertex * 16 + offset))); };
    const double across = units / kSkyTileUnits - tile;
    const double top = corner(1, 2), bottom = corner(2, 2);
    const double down = top != bottom ? std::clamp((top - height) / (top - bottom), 0.0, 1.0) : 0.0;
    const double u = (corner(1, 8) + across * (corner(0, 8) - corner(1, 8))) / 32.0;
    const double v = (corner(1, 10) + down * (corner(2, 10) - corner(1, 10))) / 32.0;
    const int x = std::clamp(int(u), 0, 63), y = std::clamp(int(v), 0, 31);
    return from_5551(std::uint16_t(half(rdram, image + std::uint32_t(y * 64 + x) * 2)));
}

Color evening_color(const Color& art, double units, double height, double sun_units) {
    const double up = std::clamp(height / kTop, 0.0, 1.0);
    double beside = std::abs(wrap(units) - wrap(sun_units));
    beside = std::min(beside, kUnits - beside);
    const double toward = 0.5 + 0.5 * std::cos(beside * 2 * kSkyPi / kUnits);
    const double sun_height = kSkySunHeight * lambo::weather::sun_height({1, 0, false});
    const double away = std::hypot(beside, (height - sun_height) * 1.25);

    Color color = clear_evening(up);
    for (float& c : color) c *= float(0.60 + 0.42 * toward);
    // The artwork's clouds are its palest parts: lit from below on the sun's side, grey-violet
    // on the other.
    const double white = std::min({art[0], art[1], art[2]}), light = 0.30 * art[0] + 0.59 * art[1] + 0.11 * art[2];
    const Color lit{1.0f, 0.60f, 0.40f}, shaded{0.34f, 0.24f, 0.34f};
    const Color cloud = mix(shaded, lit, toward * (1.0 - 0.45 * up));
    color = mix(color, cloud, 0.62 * smooth(white, 0.42, 0.85));
    const double shape = 0.70 + 0.45 * light;
    const double glow = 0.50 * std::exp(-away / 30) + 0.26 * std::exp(-away / 110), disc = 1 - smooth(away, 5.0, 7.5);
    constexpr Color kGlow{1.0f, 0.66f, 0.30f}, kDisc{1.0f, 0.95f, 0.78f};
    for (std::size_t c = 0; c < 3; ++c) color[c] = float(color[c] * shape + glow * kGlow[c]);
    color = mix(color, kDisc, disc);
    // Below the horizon there is haze, darker the lower it is.
    if (height < 0) color = mix(color, {0.30f, 0.18f, 0.14f}, 0.8 * smooth(-height, 0, 48));
    for (float& c : color) c = std::clamp(c, 0.0f, 1.0f);
    return color;
}

Color sunset_color(std::uint8_t* rdram, std::uint32_t header, int track, double units, double height) {
    // Points of the artwork are 2 units apart across, and up from the seam between its two
    // rows. The evening sky is finer.
    constexpr double kSeam = 32, kLine = 96.0 / 47;
    const double u = units / 2 - 0.5, v = (height - kSeam) / kLine - 0.5, left = std::floor(u), lower = std::floor(v);
    const auto art = [&](double column, double row) {
        return circuit_color(rdram, header, track, wrap((column + 0.5) * 2), std::clamp(kSeam + (row + 0.5) * kLine, kBottom, kTop));
    };
    const Color smoothed = mix(mix(art(left, lower), art(left + 1, lower), u - left),
                               mix(art(left, lower + 1), art(left + 1, lower + 1), u - left), v - lower);
    // Units count from +Z towards -X and headings towards +X.
    return evening_color(smoothed, units, height, -half(rdram, 0x800A2FB8u) * kUnits / 360.0);
}

// What a column of tiles is made from: the place of the sun, and points of the artwork behind it
// and next to it. Another race can change all of them without another circuit number.
static std::uint32_t source_of(std::uint8_t* rdram, int column, std::uint32_t header) {
    std::uint32_t sum = 2166136261u;
    const auto add = [&](std::uint32_t value) { sum = (sum ^ value) * 16777619u; };
    add(header);
    add(std::uint32_t(half(rdram, 0x800A2FB8u)));
    const double left = column * kUnits / 64, right = left + kUnits / 64;
    const int first = int(wrap(left - 2) / kSkyTileUnits), last = int(wrap(right + 2) / kSkyTileUnits);
    for (int row = 0; row < LAMBO_SKY_ROWS; ++row) for (const int tile : {first, last}) {
        const std::uint32_t image = texture_of(rdram, header, row, tile);
        add(image);
        // 32 points on a slant, so that they are in every column and row of the picture.
        for (std::uint32_t point = 0; image && point < 32; ++point) add(std::uint32_t(half(rdram, image + point * (64 + 2) * 2 % 4096)));
    }
    return sum;
}

std::uint32_t sunset_tile(std::uint8_t* rdram, int column, int row, int track, std::uint32_t header) {
    static struct { std::uint32_t address, source; } tiles[6][8][64]{};
    if (track < 0 || track >= 6 || row < 0 || row >= 8 || column < 0 || column >= 64) return 0;
    auto& [address, made_from] = tiles[track][row][column];
    const std::uint32_t source = source_of(rdram, column, header);
    if (address && made_from == source) return address;
    if (!address) {
        auto* allocation = static_cast<std::uint8_t*>(recomp::alloc(rdram, 4096));
        if (!allocation) return 0;
        address = 0x80000000u + std::uint32_t(allocation - rdram);
    }
    made_from = source;
    for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x) {
        const Color color = sunset_color(rdram, header, track, (column * 32 + x + 0.5) * kUnits / 2048,
                                         kTop - (row * 32 + 31 - y + 0.5) * (kTop - kBottom) / 256);
        std::uint32_t pixel = 255;
        for (std::size_t c = 0; c < 3; ++c) pixel |= std::uint32_t(std::lround(color[c] * 255)) << (24 - 8 * c);
        MEM_W(0, at(address + std::uint32_t(32 * y + x) * 4)) = std::int32_t(pixel);
    }
    return address;
}

} // namespace lambo::sky
