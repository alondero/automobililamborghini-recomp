#pragma once
#include <cstdint>

#include "lambo_weather.h"

namespace lambo::weather {
Settings settings();                 // from graphics.json
void tick(std::uint8_t* rdram);      // game thread, once per update and before the game's own part of it
} // namespace lambo::weather
