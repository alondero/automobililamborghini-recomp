#pragma once
// The paint shop over the launcher or the game. Render thread only.
#include "lambo_quick_race_page.h"

namespace lambo::ui {

void open_paint_shop(QuickRaceFrom from);
void tick_paint_shop();
void shutdown_paint_shop();

} // namespace lambo::ui
