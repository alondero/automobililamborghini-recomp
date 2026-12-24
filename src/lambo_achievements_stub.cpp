// SPDX-License-Identifier: GPL-3.0-or-later
// RetroAchievements where the port has no HTTP transport (Android). The callers stay
// the same, and rcheevos is not built.
#include "lambo_achievement_chime.h"
#include "lambo_achievements.h"

namespace lambo::http {
bool available() { return false; }
Response perform(const Request&) { return {0, {}, "Not available on this platform"}; }
}

namespace lambo::achievements {
void initialize(Options) {}
void vi_frame(const uint8_t*, bool) {}
bool flush(std::chrono::milliseconds) { return true; }
void chime::mix(int16_t*, size_t, uint32_t) {}
}

void lambo_achievements_game_tick(uint8_t*) {}
extern "C" void lambo_achievements_state_loaded() {}
