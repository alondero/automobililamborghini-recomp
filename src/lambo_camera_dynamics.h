#pragma once

#include "lambo/telemetry.h"

// Camera movement that follows the car: a view that widens with speed, a chase
// distance that gives way to acceleration, a lean in corners, and shake. It is
// arithmetic only: one step is one game update, 1/30 s. The player's camera
// (lambo_camera_control.cpp) owns the state and answers guest/race_camera.c.
// docs/race-camera-source.md has the contract.
namespace lambo::camera {

// Everything off is the original camera: every part of Motion is then exactly 0.
struct DynamicsSettings {
    float speed_fov{};     // degrees added at full speed for a 40 degree view, 0 to 20
    bool chase{};          // distance, sideways and lean movement
    float shake{};         // share of the full shake, 0 to 1
};

struct Motion {
    float fov{};    // degrees, for a 40 degree view
    float pull{};   // extra chase distance, as a fraction of the view's
    float sway{};   // world units to the right of the view
    float roll{};   // degrees, clockwise as the player sees the world lean
    float shake_x{}, shake_y{}; // world units
};

inline constexpr float kMaxSpeedFov = 20.0f;
inline constexpr float kSpeedFovStart = 80.0f, kSpeedFovEnd = 320.0f; // km/h
inline constexpr float kMaxPull = 0.14f, kMinPull = -0.08f;
inline constexpr float kMaxSway = 70.0f, kMaxRoll = 2.5f;
inline constexpr float kMaxShake = 14.0f;
inline constexpr int kShakeUpdates = 14; // an impulse is over before half a second

// Degrees for a speed on the speedometer. It never falls as the speed rises.
float speed_fov(float kilometres_per_hour, float maximum);

class Dynamics {
public:
    // `car` is null while there is no sample, as before the first update of a race.
    // A sample with the same `update` as the last one is not a new one.
    void step(const LamboVehicleTelemetry* car, const DynamicsSettings& settings);
    void reset() { *this = {}; }
    const Motion& motion() const { return motion_; }

private:
    // Critically damped, solved exactly: it cannot overshoot or gain energy.
    struct Spring {
        float value{}, speed{};
        void step(float target, float rate);
    };
    Motion motion_{};
    Spring fov_, pull_, sway_, roll_;
    float acceleration_{};      // smoothed, world units per update per update
    float forward_speed_{}, fall_speed_{};
    float shake_strength_{};    // of the impulse that is running, 0 to 1
    int shake_left_{};          // updates until it is over
    unsigned noise_{};
    int gear_{}, airborne_{};
    unsigned update_{};
    bool started_{};
};

} // namespace lambo::camera
