// SPDX-License-Identifier: GPL-3.0-or-later
// Decides, on the game thread, whether the running game is one the achievements
// were written for. See docs/achievements.md.
#include "lambo_achievements.h"

#include <algorithm>

#include "lambo_cheats.h"
#include "lambo_mods.h"
#include "lambo_reset.h"
#include "lambo_track_patch.h"
#include "lambo_wdc_track.h"

// Once per game update, from src/lambo_frame_seams.cpp.
void lambo_achievements_game_tick(uint8_t* rdram) {
    using namespace lambo;
    const bool cheating = std::any_of(cheats::catalog.begin(), cheats::catalog.end(),
        [](const auto& entry) { return cheats::enabled(entry.cheat); });
    // The standalone package's courses cannot be told apart from the stock circuit here,
    // so it pauses the whole session. Mods are chosen before the game starts.
    static const bool replaced_tracks = track_patch::active_package_id() != 0 || mods::standalone_wdc_enabled();
    achievements::set_paused(cheating ? "a cheat is on"
        : replaced_tracks || wdc::course_installed(rdram) ? "this is not an original track" : nullptr);

    static unsigned resets = lambo_reset_generation();
    if (const unsigned now = lambo_reset_generation(); now != resets) {
        resets = now;
        achievements::request_progress_reset();
    }
}

extern "C" void lambo_achievements_state_loaded() { lambo::achievements::request_progress_reset(); }
