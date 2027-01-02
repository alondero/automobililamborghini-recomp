// For tests that link code which asks the replay viewer: it is never open here.
#pragma once
#include "lambo_replay_viewer.h"

namespace lambo::viewer {
bool on_screen() { return false; }
bool watching() { return false; }
float field_of_view() { return 0; }
bool from_hood() { return false; }
float speed() { return 0; }
void record_effects(const std::array<vfx::Car, vfx::kCars>&, const std::vector<vfx::Touch>&, bool) {}
const vfx::Effects& shown_effects(float& ahead) {
    static const vfx::Effects none;
    ahead = 0;
    return none;
}
} // namespace lambo::viewer
