// Developer aid: changes settings at fixed updates of a race, so that one run shows a
// scene with and without a feature. LAMBO_SETTINGS_STEPS holds a JSON list such as
// [{"frame": 300, "set": {"post_bloom": "High"}, "orbit": "35:8", "hold_ms": 3000}]. Frames count
// updates of the race state, pause included. docs/automation-harness.md describes it.
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include "json/json.hpp"
#include "lambo_camera_control.h"
#include "lambo_config.h"
#include "lambo_log.h"
#include "recomp.h"

namespace {

struct Step {
    int frame;
    std::string settings;
    std::string orbit; // of the camera, as in LAMBO_CAMERA_ORBIT; empty leaves it
    int hold;          // milliseconds that the finished picture before this update stays on the screen
};

std::vector<Step> read_steps() {
    std::vector<Step> steps;
    const char* text = std::getenv("LAMBO_SETTINGS_STEPS");
    if (text == nullptr) return steps;
    try {
        const auto document = nlohmann::json::parse(text);
        for (const auto& step : document) steps.push_back({step.at("frame").get<int>(), step.at("set").dump(), step.value("orbit", ""), step.value("hold_ms", 0)});
    } catch (const nlohmann::json::exception& error) {
        LAMBO_LOG_WARN("steps", "LAMBO_SETTINGS_STEPS ignored: %s\n", error.what());
        steps.clear();
    }
    return steps;
}

} // namespace

extern "C" void lambo_settings_steps_tick(std::uint8_t* rdram) {
    static const std::vector<Step> steps = read_steps();
    static int frame = 0;
    static std::size_t next = 0;
    if (next == steps.size() || MEM_H(0, static_cast<gpr>(static_cast<std::int32_t>(0x800CE6ACu))) != 8) return;
    if (++frame < steps[next].frame) return;
    try {
        lambo::config::merge_settings(steps[next].settings);
    } catch (const nlohmann::json::exception& error) {
        LAMBO_LOG_WARN("steps", "step %d has a bad value: %s\n", int(next) + 1, error.what());
    }
    if (!steps[next].orbit.empty()) lambo::camera::fix_orbit(steps[next].orbit.c_str());
    ++next;
    LAMBO_LOG_INFO("steps", "step=%d frame=%d set=%s\n", int(next), frame, steps[next - 1].settings.c_str());
    // The game thread waits, so nothing in the race moves.
    if (steps[next - 1].hold > 0) std::this_thread::sleep_for(std::chrono::milliseconds(std::min(steps[next - 1].hold, 10000)));
}
