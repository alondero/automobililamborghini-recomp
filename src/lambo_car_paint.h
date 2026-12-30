#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

// Reflections on cars (docs/car-reflections.md). The game thread describes the light of
// each race picture; the renderer asks for the surface of each draw.
namespace lambo::paint {

// The values are RT64's SURFACE_REFLECTION_ numbers.
enum class CarSurfaceClass { None, CarBodyPaint, CarGlass, CarChromeWheel };

// Matrix groups of a car and of the parts attached to it have this bit (lambo_interpolation.cpp).
inline constexpr std::uint32_t kCarGroupMask = 0xFFF80000u;
inline constexpr std::uint32_t kCarGroup = 0x10080000u;

// One draw, as RT64 sees it. order is the place of its matrix in its matrix group.
struct Draw {
    std::uint32_t matrix_id = 0, order = 0, faces = 0;
    std::uint32_t other_mode = 0, combine_high = 0, combine_low = 0, geometry = 0;
};
CarSurfaceClass classify(const Draw& draw);

// Everything around the car, RGBA. The picture starts at +Z, turns towards -X and goes
// from straight up to straight down.
struct Panorama {
    static constexpr int kWidth = 256, kHeight = 128;
    std::vector<std::uint8_t> pixels;
};
using Color = std::array<float, 3>; // 0 to 1
// The sky's artwork: units along its ring (0 to 1024) and height above the horizon
// (-128 to 128), as in lambo_sky_panorama.h. The ground is made from its horizon.
Panorama make_panorama(const std::function<Color(double units, double height)>& sky);

inline constexpr int kObjects = 64;
struct Scene {
    std::array<float, 3> sun{0.0f, 1.0f, 0.0f}; // unit vector to it, in the world
    float sun_light = 0.0f;                     // 0 at night and in rain
    std::array<float, kObjects> outdoors{};     // for each object: 1 in the open, low in a tunnel
    std::shared_ptr<const Panorama> panorama;
};

// Game thread. Null while the setting is off or without a sky.
std::shared_ptr<const Scene> capture(std::uint8_t* rdram);

} // namespace lambo::paint
