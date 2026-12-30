#pragma once
#include <array>
#include <cstdint>

namespace lambo::night {
struct Car {
    float x, y, z;
    float forward_x, forward_z;
};
struct Frame {
    bool active = false;
    unsigned count = 0;
    std::array<Car,16> cars{};
};
void publish(uint8_t* rdram, int slot);
// RGBA of one pixel of the night sky: 2048 around and 256 from top to bottom.
uint32_t sky_color(int x, int y, int circuit);
uint32_t sky_tile(uint8_t* rdram, int column, int row, int circuit);
Frame take(uint32_t root);
}
