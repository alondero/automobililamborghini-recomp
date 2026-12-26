#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>

// The sky artwork is a ring around the camera: eight tiles of 128 units to a full
// turn. A ring of that length has this radius, so a unit of artwork covers the same
// angle across and up, and the picture keeps its proportions wherever the camera
// points. Zero height is the horizon. docs/sky-panorama.md.
inline constexpr double kSkyPi = 3.14159265358979323846;
inline constexpr int kSkyTiles = 8;
inline constexpr double kSkyTileUnits = 128.0;
inline constexpr double kSkyRadius = kSkyTiles * kSkyTileUnits / (2.0 * kSkyPi);
inline constexpr int kSkySlicesPerTile = 8;
inline constexpr int kSkySlices = kSkyTiles * kSkySlicesPerTile;

// Vertices hold eight steps to a unit and the view matrix divides by eight, which
// puts the ring 163 units away and every point nearer than the shortest far plane,
// 275 with three or four players. The ends of the ring close at a point above and below.
inline constexpr double kSkyVertexScale = 8.0;
inline constexpr int kSkyMatrixDivisor = 8;
inline constexpr int kSkyApex = 1700;

using SkyVector = std::array<double, 3>;

// The guest scrolls the artwork left as the camera turns right, and measures the
// camera's direction the other way round, from +Z towards +X.
inline SkyVector lambo_sky_ring(double units, double height) {
    const double angle = units * 2.0 * kSkyPi / (kSkyTiles * kSkyTileUnits);
    return {-kSkyRadius * std::sin(angle), height, kSkyRadius * std::cos(angle)};
}

inline SkyVector lambo_sky_normal(const SkyVector& v) {
    const double length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    return length > 0.0 ? SkyVector{v[0] / length, v[1] / length, v[2] / length} : SkyVector{};
}

inline double lambo_sky_angle(const SkyVector& a, const SkyVector& b) {
    return std::acos(std::clamp(a[0] * b[0] + a[1] * b[1] + a[2] * b[2], -1.0, 1.0));
}

// From the middle of the view to its corner. A paused game builds no new list, so
// this also covers windows that are resized up to 8:1. Two-player views have half
// the height. Invalid input asks for the whole sky.
inline double lambo_sky_half_angle(double vertical_fov, double aspect, bool two_player) {
    const double half_height = std::tan(vertical_fov * kSkyPi / 360.0);
    const double half_width = half_height * std::max(8.0, aspect) * (two_player ? 2.0 : 1.0);
    const double corner = std::hypot(half_width, half_height);
    return std::isfinite(corner) && half_height > 0.0 ? std::atan(corner) : kSkyPi;
}

// Whether any part of a piece can be in view. Directions are unit vectors.
inline bool lambo_sky_in_view(std::initializer_list<SkyVector> corners, const SkyVector& forward,
                              double half_angle) {
    SkyVector sum{};
    for (const SkyVector& corner : corners)
        for (int i = 0; i < 3; ++i) sum[i] += corner[i];
    const SkyVector middle = lambo_sky_normal(sum);
    double reach = 0.0;
    for (const SkyVector& corner : corners) reach = std::max(reach, lambo_sky_angle(middle, corner));
    return !(lambo_sky_angle(middle, forward) > half_angle + reach + 0.01);
}

// Where the game's own flare expects the sun, 43.3 units above the horizon: its
// picture has the sun 65 pixels above the middle at 1.5 pixels a unit.
inline constexpr double kSkySunHeight = 65.0 / 1.5;

// Zero when RT64 is unavailable (the diagnostic renderer uses the stock sky).
extern "C" float lambo_sky_target_aspect();
extern "C" float lambo_camera_sky_vertical_fov(uint8_t* rdram);
extern "C" void lambo_sky_extend_panorama(unsigned char* rdram);
extern "C" void lambo_sky_panorama_start(unsigned char* rdram);
