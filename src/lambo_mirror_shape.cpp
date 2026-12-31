// The rear-view mirror's place on the screen and the shape of its frame. Plain
// arithmetic, without the game or the renderer. docs/rear-view-mirror.md
#include "lambo_mirror.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "../guest/mirror_shape.h"

namespace lambo::mirror {
namespace {

constexpr float kPi = 3.14159265f;
constexpr float kRound = 5.0f, kFrame = 2.6f; // the glass's corners and the frame's width

struct Shade { float r, g, b, a; };
std::uint32_t pack(const Shade& s) {
    const auto part = [](float v) { return std::uint32_t(std::lround(std::clamp(v, 0.0f, 255.0f))); };
    return part(s.r) << 24 | part(s.g) << 16 | part(s.b) << 8 | part(s.a);
}
Shade mix(const Shade& a, const Shade& b, float t) {
    return {std::lerp(a.r, b.r, t), std::lerp(a.g, b.g, t), std::lerp(a.b, b.b, t), std::lerp(a.a, b.a, t)};
}

// The glass's rounded outline, moved outwards by `out` pixels.
std::vector<Corner> outline(const Glass& glass, float out) {
    const float radius = std::max(kRound + out, 0.0f);
    const float left = float(glass.left) + kRound, right = float(glass.left + glass.width) - kRound;
    const float top = float(glass.top) + kRound, bottom = float(glass.top + glass.height) - kRound;
    std::vector<Corner> points;
    for (int corner = 0; corner < 4; ++corner) {
        const float x = corner == 0 || corner == 3 ? left : right, y = corner < 2 ? top : bottom;
        for (int i = 0; i < kArc; ++i) {
            const float angle = kPi * (1.0f + 0.5f * (float(corner) + float(i) / float(kArc - 1)));
            points.push_back({x + radius * std::cos(angle), y + radius * std::sin(angle), 0});
        }
    }
    return points;
}

} // namespace

Glass place(bool original_hud, bool arcade) {
    // Below the original display's time, or its larger countdown. The native display
    // moves out of the way: src/ui/lambo_race_hud_view.cpp
    const int top = !original_hud ? 9 : arcade ? 54 : 43;
    return {(320 - MIRROR_WIDTH) / 2, top, MIRROR_WIDTH, MIRROR_HEIGHT};
}

float bottom_share(const Glass& glass) { return (float(glass.top + glass.height) + kFrame + 1) / 240; }

std::vector<Corner> frame_mesh(const Glass& glass) {
    std::vector<Corner> mesh;
    const float left = float(glass.left), right = left + float(glass.width);
    const float top = float(glass.top), bottom = top + float(glass.height);
    const auto height = [&](float y) { return std::clamp((y - top) / (bottom - top), 0.0f, 1.0f); };
    const auto quad = [&](Corner a, Corner b, Corner c, Corner d) { mesh.insert(mesh.end(), {a, b, c, d}); };

    // Coated glass is a little bluer than the road, and lighter at the top. These colours
    // look lighter on the screen, which adds the console's gamma.
    const std::uint32_t light = pack({70, 110, 160, 22}), dark = pack({0, 1, 4, 34});
    quad({left, top, light}, {right, top, light}, {right, bottom, dark}, {left, bottom, dark});

    // From the inside out: the shade of the frame on the glass, a thin bright edge, the
    // body, lit from above, and the shadow on the view behind.
    struct Ring { float inner, outer; Shade inner_top, inner_bottom, outer_top, outer_bottom; };
    const std::array<Ring, 4> rings{{
        {-3.5f, 0.0f, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 150}, {0, 0, 0, 110}},
        {0.0f, 0.5f, {62, 66, 72, 255}, {22, 24, 27, 255}, {26, 28, 31, 255}, {8, 9, 10, 255}},
        {0.5f, kFrame, {7, 7, 8, 255}, {2, 2, 3, 255}, {24, 26, 29, 255}, {1, 1, 1, 255}},
        {kFrame, kFrame + 3.0f, {0, 0, 0, 120}, {0, 0, 0, 150}, {0, 0, 0, 0}, {0, 0, 0, 0}},
    }};
    for (const Ring& ring : rings) {
        const auto inner = outline(glass, ring.inner), outer = outline(glass, ring.outer);
        const auto shaded = [&](Corner corner, const Shade& above, const Shade& below) {
            corner.rgba = pack(mix(above, below, height(corner.y)));
            return corner;
        };
        for (std::size_t i = 0; i < inner.size(); ++i) {
            const std::size_t next = (i + 1) % inner.size();
            quad(shaded(inner[i], ring.inner_top, ring.inner_bottom), shaded(outer[i], ring.outer_top, ring.outer_bottom),
                 shaded(outer[next], ring.outer_top, ring.outer_bottom), shaded(inner[next], ring.inner_top, ring.inner_bottom));
        }
    }
    return mesh;
}

} // namespace lambo::mirror
