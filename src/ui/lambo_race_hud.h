#pragma once

namespace lambo::ui {

// The native race display of the setting hud_style. Call both on the presentation
// thread, under the frontend mutex.
void tick_race_hud();
void shutdown_race_hud();

} // namespace lambo::ui
