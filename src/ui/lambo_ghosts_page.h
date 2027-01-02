#pragma once
// The ghosts page over the launcher or the game. Render thread only.
#include "lambo_quick_race_page.h"

namespace lambo::ui {

void open_ghosts(QuickRaceFrom from);
void tick_ghosts();
void shutdown_ghosts();

} // namespace lambo::ui
