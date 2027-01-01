// Feedback in a controller's triggers, from the read-only car telemetry: impulse
// triggers of Xbox controllers and adaptive triggers of the DualSense.
// docs/force-feedback.md.
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <span>

#include <SDL.h>

#include "lambo/telemetry.h"

namespace lambo::haptics {

struct Settings {
    bool rumble = false;    // impulse triggers
    bool adaptive = false;  // DualSense resistance
    float strength = 1.0f;  // 0 to 1
};

struct Triggers {
    float left = 0.0f;      // pulse, 0 to 1: the brakes lock the wheels
    float right = 0.0f;     // 0 to 1: the driven wheels spin
    float brake = 0.0f;     // 0 to 1, for the resistance of the brake
    bool shift = false;     // a gear has just gone in
    bool driving = false;
};

// Full brake below this wheel rate stops the wheel: hold_brake() in
// guest/vehicle_physics.c.
inline constexpr float kLockRate = 2000.0f;

class Feel {
public:
    // `car` is null when nobody drives.
    Triggers step(const LamboVehicleTelemetry* car, float seconds);
private:
    float pulse_ = 0.0f, shift_left_ = 0.0f;
    int gear_ = 0;
    bool driving_ = false;
};

// The DualSense output report that SDL_GameControllerSendEffect takes. Only the
// triggers are marked as changed, so rumble and lights stay SDL's.
using DualSensePacket = std::array<std::uint8_t, 47>;
DualSensePacket dualsense_packet(const Triggers& triggers, float strength);
bool is_dualsense(std::uint16_t vendor, std::uint16_t product);

// SDL main thread only. A controller without a feature is asked once and then left alone.
class Output {
public:
    static constexpr Uint32 kRumbleMs = 250, kRenewMs = 100;
    void apply(std::span<SDL_GameController* const> controllers, const Triggers& triggers,
               const Settings& settings, Uint32 now);
    // Releases the triggers of every controller that is still connected.
    void close();
private:
    struct Pad {
        bool no_rumble = false, no_adaptive = false;
        Uint16 left = 0, right = 0;
        Uint32 rumbled = 0;
        DualSensePacket sent = dualsense_packet({}, 0.0f);
    };
    void drive(SDL_GameController* controller, Pad& pad, const Triggers& triggers,
               const Settings& settings, Uint32 now);
    std::map<SDL_JoystickID, Pad> pads_;
};

} // namespace lambo::haptics
