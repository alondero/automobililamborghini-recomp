#pragma once
#include <array>
#include <cstdint>
#include <memory>

#include "lambo_car_paint.h"
#include "lambo_paint_shop.h"

// What the renderer's scene effects need to know about a race picture. The game
// thread fills it when a graphics task is complete; the task's display list and its
// Frame reach the renderer together. docs/post-processing.md has the contract.
namespace lambo::scene {

inline constexpr int kViews = 4;

struct Frame {
    bool race = false;                  // the display list draws a race
    std::array<float, kViews> blur{};   // speed blur of each view, 0 to 1 of the setting
    bool showroom = false;              // or the showroom
    float showroom_light = 0;           // 0 while it is dark, 1 when it is lit
    std::shared_ptr<const lambo::paint::Scene> paint; // reflections on cars; null when off
    std::array<lambo::paint_shop::Shine, lambo::paint::kObjects> shine{}; // and how each object shines in them
};

// Matrix groups of draws that emit light have this bit (lambo_interpolation.cpp).
inline constexpr std::uint32_t kEmissiveGroupMask = 0xFFF40000u;
inline constexpr std::uint32_t kEmissiveGroup = 0x10040000u;

// The share of the full speed blur at a speed on the speedometer, 0 to 1.
float speed_blur(float kilometres_per_hour);

// Follows a target without a jump, once for each picture.
float ease_blur(float value, float target);

void publish(std::uint8_t* rdram, std::uint32_t root);
Frame take(std::uint32_t root);

} // namespace lambo::scene

extern "C" void lambo_scene_publish(std::uint8_t* rdram, std::uint32_t root);
