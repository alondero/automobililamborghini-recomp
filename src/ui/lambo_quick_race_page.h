#pragma once
// The quick race page over the launcher or the game. Render thread only.
#include <functional>

namespace lambo::ui {

enum class QuickRaceFrom { Launcher, Settings }; // where Back leads

void open_quick_race(QuickRaceFrom from);
// ensure_game returns whether the game runs or could be started.
void tick_quick_race(const std::function<bool()>& ensure_game);
void shutdown_quick_race();

} // namespace lambo::ui
