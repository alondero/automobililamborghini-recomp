// Developer aid: changes settings at fixed updates of a race, so that one run shows a
// scene with and without a feature. LAMBO_SETTINGS_STEPS holds a JSON list such as
// [{"frame": 300, "set": {"post_bloom": "High"}}]. Frames count updates of the race
// state, pause included. docs/automation-harness.md describes it.
#include <cstdlib>
#include <string>
#include <vector>

#include "json/json.hpp"
#include "lambo_config.h"
#include "lambo_log.h"
#include "recomp.h"

namespace {

struct Step {
    int frame;
    std::string settings;
};

std::vector<Step> read_steps() {
    std::vector<Step> steps;
    const char* text = std::getenv("LAMBO_SETTINGS_STEPS");
    if (text == nullptr) return steps;
    try {
        const auto document = nlohmann::json::parse(text);
        for (const auto& step : document) steps.push_back({step.at("frame").get<int>(), step.at("set").dump()});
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
    lambo::config::merge_settings(steps[next].settings);
    ++next;
    LAMBO_LOG_INFO("steps", "step=%d frame=%d set=%s\n", int(next), frame, steps[next - 1].settings.c_str());
}
