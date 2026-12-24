#include "lambo_camera_control.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <optional>

#include "lambo_race_field.h"
#include "recomp.h"
#include "../guest/camera_orbit.h"

namespace lambo::camera {
namespace {

constexpr float kStep = 1.0f / 30.0f; // the game update stays at 30 Hz
constexpr float kYawRate = 170.0f;    // degrees a second at full stick
constexpr float kPitchRate = 80.0f;
constexpr float kCockpitUp = -4.0f;
constexpr int kReturnDelay = 30;      // updates after the stick is let go
constexpr float kReturnShare = 0.14f; // of the remaining angle, each update
// Below the 20 degrees that the renderer takes for a camera cut
// (docs/interpolation.md).
constexpr float kReturnMax = 9.0f;
constexpr float kReturnMin = 0.25f;
constexpr float kZoomStep = kWideZoom / 12.0f;

struct Player {
    Orbit orbit;
    bool wide{};
    float zoom{};
};

std::mutex settings_mutex;
Settings current_settings;
std::array<std::atomic<Stick>, kPlayers> sticks{};
std::array<std::atomic<int>, kPlayers> view_requests{};
std::atomic<unsigned> stick_players{};
std::atomic<unsigned> view_players{};
// Game thread only.
std::array<Player, kPlayers> states;

float toward_zero(float value) {
    const float step = std::clamp(std::abs(value) * kReturnShare, kReturnMin, kReturnMax);
    return std::abs(value) <= step ? 0.0f : value - std::copysign(step, value);
}

int half(uint8_t* rdram, uint32_t address) {
    return MEM_H(0, static_cast<gpr>(static_cast<int32_t>(address)));
}

// Capture aids: LAMBO_CAMERA_ORBIT=yaw:pitch in degrees and LAMBO_CAMERA_VIEW=0..4,
// where 4 is the wide view. Both hold for the whole run.
struct Overrides {
    std::optional<std::array<float, 2>> orbit;
    std::optional<View> view;
};
const Overrides& overrides() {
    static const Overrides values = [] {
        Overrides result;
        float yaw = 0, pitch = 0;
        if (const char* text = std::getenv("LAMBO_CAMERA_ORBIT");
            text && std::sscanf(text, "%f:%f", &yaw, &pitch) == 2 && std::isfinite(yaw) && std::isfinite(pitch))
            result.orbit = {std::remainder(yaw, 360.0f), std::clamp(pitch, -60.0f, 60.0f)};
        int view = 0;
        if (const char* text = std::getenv("LAMBO_CAMERA_VIEW");
            text && std::sscanf(text, "%d", &view) == 1 && view >= 0 && view <= kGameViews)
            result.view = view == kGameViews ? View{kWideBase, true} : View{view, false};
        return result;
    }();
    return values;
}

} // namespace

View next_view(View current, int players) {
    if (current.wide) return {kCockpitView, false};
    const int next = current.game_view + (players >= 3 ? 2 : 1);
    if (next >= kGameViews) return {kWideBase, true};
    return {next, false};
}

void Orbit::step(Stick stick, const Settings& settings, bool cockpit) {
    const auto shaped = [](float value) {
        value = std::isfinite(value) ? std::clamp(value, -1.0f, 1.0f) : 0.0f;
        return value * std::abs(value); // finer near the centre
    };
    const float x = settings.stick ? shaped(stick.x) : 0.0f;
    const float y = settings.stick ? shaped(stick.y) : 0.0f;
    if (x != 0.0f || y != 0.0f) {
        idle_ = 0;
        returning_ = false;
        const float speed = settings.sensitivity * kStep;
        // Stick right turns the view to the right. Stick up looks up.
        yaw_ = std::remainder(yaw_ + x * kYawRate * speed * (settings.invert_x ? -1.0f : 1.0f), 360.0f);
        pitch_ += y * kPitchRate * speed * (settings.invert_y ? -1.0f : 1.0f);
    } else {
        if (idle_ < kReturnDelay) ++idle_;
        if (returning_ || !settings.stick || (settings.recentre && idle_ >= kReturnDelay)) {
            yaw_ = toward_zero(yaw_);
            pitch_ = toward_zero(pitch_);
            if (yaw_ == 0.0f && pitch_ == 0.0f) returning_ = false;
        }
    }
    // The sky artwork ends just above the cockpit's stock view.
    pitch_ = cockpit ? std::clamp(pitch_, kCockpitUp, 30.0f) : std::clamp(pitch_, -15.0f, 60.0f);
}

void publish_settings(const Settings& settings) {
    std::lock_guard lock(settings_mutex);
    current_settings = settings;
    if (!std::isfinite(settings.sensitivity)) current_settings.sensitivity = 1.0f;
    current_settings.sensitivity = std::clamp(current_settings.sensitivity, 0.25f, 2.0f);
}
Settings settings() {
    std::lock_guard lock(settings_mutex);
    return current_settings;
}
void publish_stick(int player, Stick stick) {
    if (player >= 0 && player < kPlayers) sticks[player].store(stick, std::memory_order_release);
}
void request_view(int player) {
    if (player >= 0 && player < kPlayers) view_requests[player].fetch_add(1, std::memory_order_acq_rel);
}
bool stick_active(int player) {
    return player >= 0 && player < kPlayers && (stick_players.load(std::memory_order_acquire) >> player & 1u);
}
bool view_active(int player) {
    return player >= 0 && player < kPlayers && (view_players.load(std::memory_order_acquire) >> player & 1u);
}

} // namespace lambo::camera

using namespace lambo::camera;

// Once a game update, before the race frame. Codes are the word-swapped USA
// halfwords of docs/camera-sequences.md; 0x800CE808 is the pause menu.
extern "C" void lambo_camera_control_tick(uint8_t* rdram) {
    if (rdram == nullptr) return;
    const int phase = half(rdram, 0x800CE6B0u);
    const bool race = half(rdram, 0x800CE6ACu) == 8 && (phase == 2 || phase == 3) &&
                      half(rdram, 0x800CE6B4u) != 4;
    const bool paused = half(rdram, 0x800CE808u) != 0;
    const int players = std::clamp(half(rdram, 0x800CE6A4u), 0, kPlayers);
    const Settings settings = lambo::camera::settings();
    unsigned stick_mask = 0, view_mask = 0;
    for (int player = 0; player < kPlayers; ++player) {
        Player& state = states[player];
        if (!race || player >= players) {
            state = {};
            view_requests[player].store(0, std::memory_order_release);
            continue;
        }
        if (paused) continue; // hold the picture still
        const uint32_t channel = static_cast<uint32_t>(player + 1);
        const bool running = half(rdram, LAMBO_RACER_FIELD(channel, status)) == 0;
        // The pit view and a finished car have cameras of their own.
        if (!running || half(rdram, LAMBO_RACER_FIELD(channel, pit_view)) != 0)
            view_requests[player].store(0, std::memory_order_release);
        stick_mask |= 1u << player;
        if (running) view_mask |= 1u << player;
        const bool cockpit = half(rdram, 0x80900100u + channel * 2) <= 100;
        state.orbit.step(sticks[player].load(std::memory_order_acquire), settings, cockpit);
        const float zoom = state.wide ? kWideZoom : 0.0f;
        state.zoom = state.zoom < zoom ? std::min(state.zoom + kZoomStep, zoom)
                                       : std::max(state.zoom - kZoomStep, zoom);
    }
    stick_players.store(stick_mask, std::memory_order_release);
    view_players.store(view_mask, std::memory_order_release);
}

// The view that guest/race_camera.c uses from now on.
extern "C" int lambo_camera_control_view(uint8_t* rdram, int channel, int authored) {
    if (channel < 1 || channel > kPlayers || authored < 0 || authored >= kGameViews) return authored;
    Player& state = states[channel - 1];
    // The game's own view buttons, or a new race, chose another view.
    if (authored != kWideBase) state.wide = false;
    View view{authored, state.wide};
    if (overrides().view) {
        view = *overrides().view;
    } else {
        const int players = half(rdram, 0x800CE6A4u);
        for (int left = view_requests[channel - 1].exchange(0, std::memory_order_acq_rel) % (kGameViews + 1);
             left > 0; --left) {
            view = next_view(view, players);
            state.orbit.recentre();
        }
    }
    state.wide = view.wide;
    return view.game_view;
}

extern "C" float lambo_camera_control_orbit(uint8_t*, int channel, int part) {
    if (channel < 1 || channel > kPlayers) return 0.0f;
    const Player& state = states[channel - 1];
    const auto& fixed = overrides().orbit;
    switch (part) {
    case CAMERA_ORBIT_YAW: return fixed ? (*fixed)[0] : state.orbit.yaw();
    case CAMERA_ORBIT_PITCH: return fixed ? (*fixed)[1] : state.orbit.pitch();
    case CAMERA_ORBIT_ZOOM: return state.zoom;
    default: return 0.0f;
    }
}
