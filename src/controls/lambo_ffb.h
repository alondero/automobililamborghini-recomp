// Force feedback for a steering wheel: what the wheel should do, worked out from
// the read-only car telemetry, and the SDL device that does it. docs/force-feedback.md.
#pragma once
#include <cstdint>
#include <set>

#include <SDL.h>

#include "lambo/telemetry.h"

namespace lambo::ffb {

struct Settings {
    bool enabled = false;
    float strength = 0.5f;  // share of the wheel's full force
    float damping = 0.2f;   // share of the wheel's full damping
    float deadzone = 0.0f;  // weaker turning forces are left out
    bool reverse = false;   // for a wheel whose driver turns the other way
};
inline constexpr float kMaxDeadzone = 0.3f;

// Everything is a share of the wheel's full force.
struct Force {
    float torque = 0.0f;     // -1 to 1; positive turns the wheel the way that raises `steering`
    float vibration = 0.0f;  // 0 to 1
    int period_ms = 0;       // of the vibration
    float damping = 0.0f;    // 0 to 1
    bool any() const { return torque != 0.0f || vibration != 0.0f || damping != 0.0f; }
};

// Main thread. `car` is null when nobody drives: in menus, a pause or a replay.
class Feel {
public:
    Force step(const LamboVehicleTelemetry* car, const Settings& settings, float seconds);
private:
    float torque_ = 0.0f, jolt_ = 0.0f;
    std::uint32_t update_ = 0;
    bool driving_ = false;
};

// One steering wheel. SDL main thread only. It opens a wheel when a force is first
// wanted, and stops it with the last one. Each force also ends by itself, so a game
// that hangs cannot leave the wheel pulling.
class Wheel {
public:
    static constexpr Uint32 kForceMs = 500, kRenewMs = 200;
    ~Wheel() = default; // SDL may be gone by then: call close()
    void apply(const Force& force, bool reverse, Uint32 now);
    // Also forgets which devices failed, so that turning the option on tries again.
    void close();
    bool open() const { return haptic_ != nullptr; }
private:
    void find();
    bool try_open(int device);
    bool play(int effect, SDL_HapticEffect& data);
    void stop();
    void release();
    SDL_Joystick* joystick_ = nullptr;
    SDL_Haptic* haptic_ = nullptr;
    int constant_ = -1, sine_ = -1, damper_ = -1;
    Force last_;
    bool last_reverse_ = false;
    bool running_ = false, unavailable_ = false;
    Uint32 played_ = 0;
    std::set<SDL_JoystickID> rejected_;
};

} // namespace lambo::ffb
