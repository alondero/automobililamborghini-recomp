#pragma once

namespace lambo::ui {

// The Achievements settings tab and the card shown when one is earned. Call all of
// these on the presentation thread, under the frontend mutex. Android has no HTTP
// transport yet, so there they do nothing.
inline constexpr char achievements_tab_id[] = "achievements";
void create_achievements_tab();
void tick_achievements_ui();
void shutdown_achievements_ui();

} // namespace lambo::ui
