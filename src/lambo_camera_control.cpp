#include "lambo_camera_control.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <optional>

#include "lambo_camera_dynamics.h"
#include "lambo_config.h"
#include "lambo_course.h"
#include "lambo_log.h"
#include "lambo_native_ticks.h"
#include "lambo_physics.h"
#include "lambo_race_field.h"
#include "lambo_replay_viewer.h"
#include "recomp.h"
#include "../guest/camera_orbit.h"

namespace lambo::camera {
namespace {

constexpr float kStep = 1.0f / 30.0f; // the game update stays at 30 Hz
constexpr float kYawRate = 170.0f;    // degrees a second at full stick
constexpr float kPitchRate = 80.0f;
constexpr int kReturnDelay = 30;      // updates after the stick is let go
constexpr float kReturnShare = 0.14f; // of the remaining angle, each update
// Below the 20 degrees that the renderer takes for a camera cut
// (docs/interpolation.md).
constexpr float kReturnMax = 9.0f;
constexpr float kReturnMin = 0.25f;
// Tilt limits. The sky artwork ends just above the cockpit's stock view.
constexpr float kChaseUp = -15.0f, kChaseDown = 60.0f;
constexpr float kCockpitUp = -4.0f, kCockpitDown = 30.0f;
constexpr float kZoomStep = kWideZoom / 12.0f;

constexpr int kNoView = -1;
constexpr int kSplitViews = 3; // in car, far and wide
constexpr int kExtraViews = 2; // hood and bumper
static_assert(kDriverMount == CAMERA_MOUNT_DRIVER && kHoodMount == CAMERA_MOUNT_HOOD && kBumperMount == CAMERA_MOUNT_BUMPER);

struct Player {
    Orbit orbit;
    int game_view{kNoView}; // the last answer to the guest in this race
    bool wide{};
    float zoom{};
    int mount{};
    Dynamics dynamics;
    // At the end of the last update, for the pictures between that one and this.
    struct { float yaw{}, pitch{}, zoom{}; Motion motion; } before;
};

// The way from `before`, in degrees, the short way round.
float turned(float before, float now) {
    return now - std::remainder(now - before, 360.0f) * (1.0f - lambo::ticks::share());
}

std::mutex settings_mutex;
Settings current_settings;
std::array<std::atomic<uint32_t>, kPlayers> sticks{}; // see pack()
std::array<std::atomic<int>, kPlayers> view_requests{};
std::atomic<unsigned> stick_players{};
std::atomic<unsigned> view_players{};
// Game thread only.
std::array<Player, kPlayers> states;
int race_players = 0;

// Both axes in one word, so that every target has a lock-free exchange.
uint32_t pack(Stick stick) {
    const auto axis = [](float value) {
        value = std::isfinite(value) ? std::clamp(value, -1.0f, 1.0f) : 0.0f;
        return static_cast<uint32_t>(static_cast<uint16_t>(static_cast<int16_t>(std::lround(value * 32767.0f))));
    };
    return axis(stick.x) << 16 | axis(stick.y);
}
Stick unpack(uint32_t word) {
    const auto axis = [](uint32_t bits) { return static_cast<int16_t>(static_cast<uint16_t>(bits)) / 32767.0f; };
    return {axis(word >> 16), axis(word & 0xFFFFu)};
}

float toward_zero(float value) {
    const float step = std::clamp(std::abs(value) * kReturnShare, kReturnMin, kReturnMax);
    return std::abs(value) <= step ? 0.0f : value - std::copysign(step, value);
}

int half(uint8_t* rdram, uint32_t address) {
    return MEM_H(0, static_cast<gpr>(static_cast<int32_t>(address)));
}

// Read once. Both hold for the whole run.
struct Overrides {
    std::optional<Angles> orbit;
    std::optional<View> view;
};
Overrides& overrides() {
    static Overrides values{parse_orbit(std::getenv("LAMBO_CAMERA_ORBIT")),
                                  parse_view(std::getenv("LAMBO_CAMERA_VIEW"))};
    return values;
}

// LAMBO_CAM_TRACE=1 writes the movement twice a second, for a scenario to check.
void trace(int player, const LamboVehicleTelemetry* car, const Motion& motion) {
    static const bool on = [] {
        const char* value = std::getenv("LAMBO_CAM_TRACE");
        return value && value[0] == '1';
    }();
    static unsigned updates[kPlayers] = {};
    if (!on || !car || ++updates[player] % 15 != 0) return;
    LAMBO_LOG("camera", "motion player=%d speed=%d fov_add=%.3f pull=%.4f sway=%.2f lean=%.3f shake=%.3f side=%.2f yaw=%.4f\n",
              player + 1, car->speed, motion.fov, motion.pull, motion.sway, motion.roll,
              std::max(std::abs(motion.shake_x), std::abs(motion.shake_y)), car->side_speed, car->yaw_rate);
}

} // namespace

void fix_orbit(const char* text) { overrides().orbit = parse_orbit(text); }

View next_view(View current, int players, bool extra) {
    if (current.wide) return {kCockpitView, false, extra ? kHoodMount : kDriverMount};
    if (current.mount == kHoodMount && extra) return {kCockpitView, false, kBumperMount};
    if (current.mount != kDriverMount) return {kCockpitView, false};
    const int next = current.game_view + (players >= 3 ? 2 : 1);
    if (next >= kGameViews) return {kWideBase, true};
    return {next, false};
}

std::optional<Angles> parse_orbit(const char* text) {
    float yaw = 0, pitch = 0;
    char extra = 0;
    if (!text || std::sscanf(text, "%f:%f%c", &yaw, &pitch, &extra) != 2 || !std::isfinite(yaw) ||
        !std::isfinite(pitch)) return {};
    return Angles{std::remainder(yaw, 360.0f), std::clamp(pitch, -60.0f, 60.0f)};
}

std::optional<View> parse_view(const char* text) {
    int view = 0;
    char extra = 0;
    if (!text || std::sscanf(text, "%d%c", &view, &extra) != 1 || view < 0 || view > kGameViews + kExtraViews) return {};
    if (view > kGameViews) return View{kCockpitView, false, view - kGameViews};
    return view == kGameViews ? View{kWideBase, true} : View{view, false};
}

void Orbit::step(Stick stick, const Settings& settings, bool cockpit) {
    const auto axis = [](float value) { return std::isfinite(value) ? std::clamp(value, -1.0f, 1.0f) : 0.0f; };
    stick = {axis(stick.x), axis(stick.y)};
    // Round, so that a rest in any direction counts, and from zero at its edge, so
    // that the camera starts slowly.
    const float push = std::hypot(stick.x, stick.y);
    const float live = push > settings.deadzone ? (push - settings.deadzone) / ((1.0f - settings.deadzone) * push) : 0.0f;
    const auto shaped = [&](float value) {
        value = std::clamp(value * live, -1.0f, 1.0f);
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
    // A view with a narrower limit is reached smoothly: the camera is still on its way.
    const float up = cockpit ? kCockpitUp : kChaseUp, down = cockpit ? kCockpitDown : kChaseDown;
    if (pitch_ > down) pitch_ = std::max(down, pitch_ - kReturnMax);
    if (pitch_ < up) pitch_ = std::min(up, pitch_ + kReturnMax);
}

void publish_settings(const Settings& settings) {
    std::lock_guard lock(settings_mutex);
    current_settings = settings;
    if (!std::isfinite(settings.sensitivity)) current_settings.sensitivity = 1.0f;
    current_settings.sensitivity = std::clamp(current_settings.sensitivity, kMinSensitivity, kMaxSensitivity);
    if (!std::isfinite(settings.deadzone)) current_settings.deadzone = Settings{}.deadzone;
    current_settings.deadzone = std::clamp(current_settings.deadzone, 0.0f, kMaxDeadzone);
}
Settings settings() {
    std::lock_guard lock(settings_mutex);
    return current_settings;
}
void publish_stick(int player, Stick stick) {
    if (player >= 0 && player < kPlayers) sticks[player].store(pack(stick), std::memory_order_release);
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

// Reads the state of the race from guest memory; it writes none.
// - Layout: big-endian words, so MEM_H swaps halfwords. All are signed 16-bit:
//   0x800CE6A4 player count, 0x800CE6AC game state (8 is a race), 0x800CE6B0 race
//   phase (2 countdown, 3 racing), 0x800CE6B4 race mode (4 is the demo) and
//   0x800CE808 pause menu (0 is none). Racer fields use LAMBO_RACER_FIELD.
// - Owner and time: the game thread, once a game update (1/30 s), from
//   lambo_frame_run before the update runs. The guest asks for the view and the
//   angles later in the same update, so nothing else needs these addresses.
// - Failure: null memory changes nothing. Any other scene clears the camera.
// - Evidence: guest/guest_globals.h, guest/race_records.h, docs/camera-sequences.md.
// - Replacement: guest source that passes these values to a host call.
extern "C" void lambo_camera_control_tick(uint8_t* rdram) {
    if (rdram == nullptr) return;
    const int phase = half(rdram, 0x800CE6B0u);
    const bool race = half(rdram, 0x800CE6ACu) == 8 && (phase == 2 || phase == 3) &&
                      half(rdram, 0x800CE6B4u) != 4;
    const bool paused = half(rdram, 0x800CE808u) != 0;
    race_players = race ? std::clamp(half(rdram, 0x800CE6A4u), 0, kPlayers) : 0;
    const Settings settings = lambo::camera::settings();
    const DynamicsSettings movement{static_cast<float>(lambo::config::camera_dynamic_fov()),
                                    lambo::config::camera_chase_dynamics(),
                                    static_cast<float>(lambo::config::camera_shake_strength())};
    unsigned stick_mask = 0, view_mask = 0;
    for (int player = 0; player < kPlayers; ++player) {
        Player& state = states[player];
        state.before = {state.orbit.yaw(), state.orbit.pitch(), state.zoom, state.dynamics.motion()};
        const auto drop_requests = [&] { view_requests[player].store(0, std::memory_order_release); };
        if (player >= race_players) {
            state = {};
            drop_requests();
            continue;
        }
        if (paused) { // hold the picture still
            drop_requests();
            continue;
        }
        const uint32_t channel = static_cast<uint32_t>(player + 1);
        const bool running = half(rdram, LAMBO_RACER_FIELD(channel, status)) == 0;
        const bool pit = half(rdram, LAMBO_RACER_FIELD(channel, pit_view)) != 0;
        if (running) view_mask |= 1u << player;
        if (!running || pit) drop_requests();
        if (pit) {
            // The pit has a camera of its own. The race view starts afresh after it.
            state.orbit.reset();
            state.dynamics.reset();
        } else {
            stick_mask |= 1u << player;
            // The stick turns the picture, and in a mirrored race the picture turns the other way.
            auto orbit = settings;
            orbit.invert_x = settings.invert_x != lambo::course::mirrored.load(std::memory_order_relaxed);
            state.orbit.step(unpack(sticks[player].load(std::memory_order_acquire)), orbit,
                             state.game_view == kCockpitView);
            const auto car = lambo::physics::latest_sample(player + 1);
            state.dynamics.step(car ? &*car : nullptr, movement);
            trace(player, car ? &*car : nullptr, state.dynamics.motion());
        }
        if (!lambo::config::camera_extra_views() && !overrides().view) state.mount = kDriverMount;
        const float zoom = state.wide ? kWideZoom : 0.0f;
        state.zoom = state.zoom < zoom ? std::min(state.zoom + kZoomStep, zoom)
                                       : std::max(state.zoom - kZoomStep, zoom);
    }
    stick_players.store(stick_mask, std::memory_order_release);
    view_players.store(view_mask, std::memory_order_release);
}

// The view that guest/race_camera.c uses from now on. Game thread, after the
// tick of the same update. It reads no guest memory; without any, or with a
// channel or view out of range, the guest's own view stands.
extern "C" int lambo_camera_control_view(uint8_t* rdram, int channel, int authored) {
    if (rdram == nullptr || channel < 1 || channel > kPlayers || authored < 0 || authored >= kGameViews)
        return authored;
    Player& state = states[channel - 1];
    if (authored != state.game_view) {
        // The game's own view buttons chose another view, or the race is new.
        if (state.game_view != kNoView) state.orbit.recentre();
        state.wide = false;
        state.mount = kDriverMount;
    }
    const bool extra = lambo::config::camera_extra_views();
    View view{authored, state.wide, state.mount};
    if (overrides().view) {
        view = *overrides().view;
    } else if (int left = view_requests[channel - 1].exchange(0, std::memory_order_acq_rel); left > 0) {
        for (left %= (race_players >= 3 ? kSplitViews : kGameViews + 1) + (extra ? kExtraViews : 0); left > 0; --left)
            view = next_view(view, race_players, extra);
        state.orbit.recentre();
    }
    state.game_view = view.game_view;
    state.wide = view.wide;
    state.mount = view.mount;
    return view.game_view;
}

extern "C" float lambo_camera_control_orbit(uint8_t*, int channel, int part) {
    if (channel < 1 || channel > kPlayers) return 0.0f;
    // A replay's cameras are their own.
    if (lambo::viewer::watching()) return part == CAMERA_MOUNT && lambo::viewer::from_hood() ? float(CAMERA_MOUNT_HOOD) : 0.0f;
    const Player& state = states[channel - 1];
    const auto& fixed = overrides().orbit;
    const Motion &motion = state.dynamics.motion(), &before = state.before.motion;
    using lambo::ticks::between;
    switch (part) {
    case CAMERA_ORBIT_YAW: return fixed ? fixed->yaw : turned(state.before.yaw, state.orbit.yaw());
    case CAMERA_ORBIT_PITCH: return fixed ? fixed->pitch : between(state.before.pitch, state.orbit.pitch());
    // The zoom of the wide view and the movement of the chase distance multiply.
    case CAMERA_ORBIT_ZOOM: {
        const float zoom = between(state.before.zoom, state.zoom), pull = between(before.pull, motion.pull);
        return pull == 0.0f ? zoom : (1.0f + zoom) * (1.0f + pull) - 1.0f;
    }
    case CAMERA_SWAY: return between(before.sway, motion.sway);
    case CAMERA_LEAN: return between(before.roll, motion.roll);
    case CAMERA_SHAKE_X: return between(before.shake_x, motion.shake_x);
    case CAMERA_SHAKE_Y: return between(before.shake_y, motion.shake_y);
    case CAMERA_MOUNT: return static_cast<float>(state.mount);
    default: return 0.0f;
    }
}

// Degrees for a 40 degree view; see lambo_camera_fov_bits. Game thread.
extern "C" float lambo_camera_speed_fov(int view) {
    if (view < 1 || view > kPlayers) return 0.0f;
    const Player& state = states[view - 1];
    return lambo::ticks::between(state.before.motion.fov, state.dynamics.motion().fov);
}
