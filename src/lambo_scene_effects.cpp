#include "lambo_scene_effects.h"

#include <algorithm>
#include <cmath>
#include <mutex>

#include "lambo_physics.h"
#include "lambo_showroom.h"
#include "lambo_replay_viewer.h"
#include "recomp.h"

namespace lambo::scene {
namespace {

std::mutex frame_mutex;
std::array<Frame, 2> pending;

// Game thread only.
std::array<float, kViews> blur{};
std::array<std::uint32_t, kViews> last_update{};

// The game owns two graphics tasks. OSTask.data_ptr is the task's address plus 0x1C0,
// as in lambo_night.cpp.
int slot_of(std::uint32_t root) {
    const std::uint32_t address = root & 0x1FFFFFFFu;
    return address == 0xBF400u ? 0 : address == 0xC6E50u ? 1 : -1;
}

int half(std::uint8_t* rdram, std::uint32_t address) { return MEM_H(0, static_cast<gpr>(static_cast<std::int32_t>(address))); }

} // namespace

float speed_blur(float kilometres_per_hour) {
    if (!(kilometres_per_hour > 0.0f)) return 0.0f; // Also not a number.
    const float share = std::clamp((kilometres_per_hour - 100.0f) / 220.0f, 0.0f, 1.0f);
    return share * share * (3.0f - 2.0f * share);
}

float ease_blur(float value, float target) {
    const float next = value + (target - value) * 0.25f;
    return std::fabs(target - next) < 0.002f ? target : next;
}

void publish(std::uint8_t* rdram, std::uint32_t root) {
    const int slot = slot_of(root);
    if (slot < 0) return;
    Frame frame;
    // Game state 8 is a race; 0x800CE6A4 holds the number of players.
    frame.race = half(rdram, 0x800CE6ACu) == 8;
    if (frame.race) frame.paint = lambo::paint::capture(rdram);
    frame.showroom = lambo::showroom::draws(rdram);
    if (frame.showroom) {
        frame.showroom_light = lambo::showroom::shown();
        frame.paint = lambo::showroom::reflections();
    }
    if (frame.paint) {
        for (int object = 0; object < lambo::paint::kObjects; ++object) frame.shine[std::size_t(object)] = lambo::paint_shop::shine(rdram, object);
    }
    const int players = std::clamp(half(rdram, 0x800CE6A4u), 1, kViews);
    for (int view = 0; view < kViews; ++view) {
        float target = 0.0f;
        if (frame.race && view < players) {
            // A paused car makes no new sample, so its view gets sharp again.
            if (lambo::viewer::watching()) {
                target = view == 0 ? speed_blur(lambo::viewer::speed()) : 0.0f;
            } else if (const auto car = lambo::physics::latest_sample(view + 1); car && car->update != last_update[view]) {
                last_update[view] = car->update;
                target = speed_blur(static_cast<float>(car->speed));
            }
        }
        blur[view] = frame.race ? ease_blur(blur[view], target) : 0.0f;
        frame.blur[view] = blur[view];
    }
    std::lock_guard lock(frame_mutex);
    pending[slot] = frame;
}

Frame take(std::uint32_t root) {
    const int slot = slot_of(root);
    if (slot < 0) return {};
    std::lock_guard lock(frame_mutex);
    const Frame frame = pending[slot];
    pending[slot] = {};
    return frame;
}

} // namespace lambo::scene

extern "C" void lambo_scene_publish(std::uint8_t* rdram, std::uint32_t root) {
    lambo::scene::publish(rdram, root);
}
