#pragma once

#include <atomic>

#include "../guest/hud_style.h"
#include "lambo_config.h"

namespace lambo::hud {

// Set while the native frontend can draw the race HUD. Without it (headless runs and
// the ports that have no frontend) the game keeps its own HUD, whatever the setting.
inline std::atomic_bool native_ready{false};

inline hud_style style() {
    if (!native_ready.load(std::memory_order_acquire)) return HUD_STYLE_ORIGINAL;
    return static_cast<hud_style>(lambo::config::choice(lambo::config::Choice::HudStyle));
}

} // namespace lambo::hud
