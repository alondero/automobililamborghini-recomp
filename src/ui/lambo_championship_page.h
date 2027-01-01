#pragma once
// The championship page over the launcher or the game. Render thread only.
#include <functional>

#include "lambo_quick_race_page.h"

namespace lambo::ui {

void open_championship(QuickRaceFrom from);
// ensure_game returns whether the game runs or could be started. Opens the standings by
// itself after a round.
void tick_championship(const std::function<bool()>& ensure_game);
void shutdown_championship();

} // namespace lambo::ui
