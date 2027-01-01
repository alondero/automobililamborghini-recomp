// The player's choices for the computer drivers: how they keep their pace, how good they
// are, and the order on the grid. The drivers themselves are guest source. docs/rivals.md.
#pragma once
#include <array>
#include <cstdint>

namespace lambo::rivals {

enum class GridOrder { Original, Random, Reverse }; // the order of "grid_order"

inline constexpr int kMinSkill = 50, kMaxSkill = 120, kNormalSkill = 100;
inline constexpr int kMostCars = 16;

// What a driver of this skill, in percent, makes of a speed for a bend and of a mistake's length.
float turn_speed(float speed, int skill);
int mistake_ticks(int ticks, int skill);

// The places of the grid by entrant; entrant 0 is player 1 and place 0 the back of the grid.
// Random uses only the seed, so a replay with the same seed has the same grid.
std::array<int, kMostCars> grid(GridOrder order, int cars, std::uint32_t seed);

// The skill of the running race, in percent; normal for the original drivers and the demo.
int skill(std::uint8_t* rdram);
} // namespace lambo::rivals
