#pragma once
// The colour of every point of the sky for the circuit's own artwork and for the evening
// sky that is made from it. Night is in lambo_night.h and rain clouds in lambo_rain.h.
// Points are units along the ring (0 to 1024) and heights above the horizon (-64 to 128),
// as in lambo_sky_panorama.h.
#include <array>
#include <cstdint>

namespace lambo::sky {

using Color = std::array<float, 3>; // 0 to 1

// The guest address of one tile of the circuit's artwork, or 0.
std::uint32_t texture_of(std::uint8_t* rdram, std::uint32_t header, int row, int tile);
Color circuit_color(std::uint8_t* rdram, std::uint32_t header, int track, double units, double height);

// The evening version of a point whose own colour is `art`. No game memory.
Color evening_color(const Color& art, double units, double height, double sun_units);
Color sunset_color(std::uint8_t* rdram, std::uint32_t header, int track, double units, double height);

// A 32x32 RGBA tile for the port's panorama, 64 around and 8 from top to bottom. The guest
// address of memory that never changes once it is written, or 0.
std::uint32_t sunset_tile(std::uint8_t* rdram, int column, int row, int track, std::uint32_t header);

} // namespace lambo::sky
