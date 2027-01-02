#pragma once
// Where the picture being built lies inside a game update. docs/native-tick-rate.md
#include <cstdint>

#include "recomp.h"

namespace lambo::ticks {
// Fragile bridge: the first two words of guest/native_ticks.h, which has the layout,
// owner and evidence. Read only, on the game thread; both are zero in the original game.
inline constexpr std::uint32_t kShift = 0x809015DCu, kNumber = 0x809015E0u;

inline float share_of_picture = 1.0f;       // game thread; only picture() writes it
// 1 when the picture ends its update, as every picture of the original game does. Below
// that for a picture between two updates: the part that has passed.
inline float share() { return share_of_picture; }
// True from the first tick of an update to its last one.
inline bool is_open(std::uint8_t* rdram) { return MEM_W(0, static_cast<gpr>(static_cast<std::int32_t>(kShift))) != 0; }
// A value that changes once an update, at the moment of this picture.
inline float between(float before, float now) { return before + (now - before) * share(); }

void picture(std::uint8_t* rdram);          // at the start of each race picture, game thread
} // namespace lambo::ticks
