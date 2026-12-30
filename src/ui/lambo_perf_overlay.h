#pragma once

namespace lambo::ui {

// The performance display of the setting performance_overlay. Call both on the
// presentation thread, under the frontend mutex.
void tick_perf_overlay();
void shutdown_perf_overlay();

} // namespace lambo::ui
