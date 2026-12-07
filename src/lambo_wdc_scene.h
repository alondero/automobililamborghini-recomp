#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <cstdint>
#include <vector>

namespace lambo::wdc {

inline constexpr uint8_t sky_row = 25;
inline constexpr uint8_t actors_row = 26;

// func_8002703C skips a course face whose flags share a bit with the mask at
// 0x8007EF4C. 0x100 is the nearest detail packet. 0x80035118 sets bit `layout`,
// so barriers closing a layout's unused branches carry that layout's bit.
inline constexpr uint32_t rejected_faces(unsigned layout) { return 0x100u | 1u << layout; }

using ActorPose = std::array<float, 10>; // XYZ, Euler XYZ, local offset XYZ, uniform scale (WDC axes).
struct ActorJoint {
    int32_t parent{-1}; // Index in the course joint array. Parents precede their children.
    ActorPose pose{};
    uint32_t flags{};
    std::vector<float> times;
    std::vector<ActorPose> keys;
};

struct SceneVertex {
    int32_t x, y, z;
    int16_t s, t;
    uint8_t r, g, b, a;
};
struct SceneTriangle {
    uint16_t texture;
    uint8_t row;
    std::array<SceneVertex, 3> vertices;
    uint16_t billboard{}; // 1-based index into the sector-local instance pivots.
};
struct AnimationKey {
    size_t index;
    float fraction;
};

// WDC 0x8002BB30 samples a time in the authored key interval. Separate
// flags control looping or reflecting before the first and after the last key.
inline AnimationKey animation_key(std::span<const float> times, unsigned flags, float t) {
    if (times.size() < 2 || (flags & 16)) return {0, 0};
    const float start = times.front(), end = times.back(), duration = end - start;
    const bool before = t < start;
    if (duration > 0 && (before || t >= end) && (flags & (before ? 1 : 2))) {
        float offset = std::fmod(t - start, duration);
        if (offset < 0) offset += duration;
        if (flags & (before ? 4 : 8)) {
            const double cycle = std::floor((double(t) - start) / duration);
            if (std::fmod(cycle, 2.0) != 0) offset = duration - offset;
        }
        t = start + offset;
    }
    if (t <= start) return {0, 0};
    if (t >= end) return {times.size() - 1, 0};
    const size_t i = size_t(std::upper_bound(times.begin(), times.end(), t) - times.begin() - 1);
    return {i, (t - times[i]) / (times[i + 1] - times[i])};
}

struct MaterialFrames {
    unsigned flags{};
    std::vector<float> times;
    std::vector<uint8_t> pixels;
};
struct SceneTexture {
    MaterialFrames texel_frames, palette_frames;
    std::vector<uint8_t> texels, palette;
    uint32_t load_block{}, load_tlut{}, tile_w0{}, tile_w1{}, size_w0{}, size_w1{};
    uint32_t combine_w0{0xfc26a004}, combine_w1{0x1ffc93f8}, primitive{0xffffffff}, environment{};
};
inline bool valid_material(const SceneTexture& t) {
    const unsigned texels = 1 + ((t.load_block >> 12) & 4095);
    const unsigned colors = 1 + ((t.load_tlut >> 14) & 1023);
    return (t.combine_w0 >> 24) == 0xfc && t.load_block >> 24 == 7 && t.texels.size() >= 2 * texels &&
           t.texels.size() <= 4096 && (t.tile_w0 >> 24) == 0xf5 && (t.size_w0 >> 24) == 0xf2 &&
           (t.tile_w1 >> 24) == 0 && (t.size_w1 >> 24) == 0 &&
           (t.palette.empty() || (t.load_tlut >> 24 == 6 && t.palette.size() >= 2 * colors && t.palette.size() <= 512));
}
struct Scene {
    std::vector<SceneTexture> textures;
    std::vector<SceneTriangle> triangles;
    std::vector<std::array<int32_t, 3>> billboard_pivots;
    std::array<float, 3> actor_origin{}; // Target game coordinates of WDC's world origin, in cm.
    std::vector<ActorJoint> actor_joints;
};
inline constexpr uint16_t untextured = 0xffff;

} // namespace lambo::wdc
