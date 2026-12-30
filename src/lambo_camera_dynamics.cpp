#include "lambo_camera_dynamics.h"

#include <algorithm>
#include <cmath>

namespace lambo::camera {
namespace {

constexpr float kStep = 1.0f / 30.0f;
// Spring rates in 1/s. A step settles in about five divided by the rate.
constexpr float kFovRate = 3.5f, kPullRate = 5.0f, kSwayRate = 5.0f, kRollRate = 5.0f;
constexpr float kAccelerationShare = 0.2f;   // of the change, each update
constexpr float kPullForAcceleration = 0.12f; // fraction for each unit of acceleration
constexpr float kPullForBraking = 0.07f;
constexpr float kShiftKick = 0.35f;          // fraction per second, when a gear goes in
constexpr float kSwayForDrift = 3.0f;        // world units for each unit of side speed
constexpr float kSwayForTurn = 5.0f;         // world units for each unit of sideways acceleration
constexpr float kRollForTurn = 0.45f;        // degrees for each unit of sideways acceleration
constexpr float kLeastAcceleration = 1.0e-3f;
constexpr float kLeastMotion = 1.0e-5f;

// Shake. Shares of the full strength.
constexpr float kRoughGround = 0.35f;        // all four wheels off the asphalt at speed
constexpr float kRoughGroundSpeed = 160.0f;  // km/h
constexpr float kWallImpactFull = 60.0f;     // world units per update
constexpr float kLandingFull = 40.0f;
constexpr int kLeastAirborne = 3;            // updates; a wheel that hops is not a jump

float finite(float value) { return std::isfinite(value) ? value : 0.0f; }

// A fixed sequence in -1 to 1, so that a replay always shakes the same way.
float noise(unsigned index, unsigned channel) {
    unsigned value = index * 0x9E3779B1u ^ channel * 0x85EBCA77u;
    value ^= value >> 15;
    value *= 0x2C1B3C6Du;
    value ^= value >> 12;
    value *= 0x297A2D39u;
    value ^= value >> 15;
    return static_cast<float>(value & 0xFFFFu) / 32767.5f - 1.0f;
}

} // namespace

float speed_fov(float kilometres_per_hour, float maximum) {
    const float share = std::clamp((finite(kilometres_per_hour) - kSpeedFovStart) / (kSpeedFovEnd - kSpeedFovStart),
                                   0.0f, 1.0f);
    // A cubic ease: no visible start or stop at either end.
    return share * share * (3.0f - 2.0f * share) * std::clamp(finite(maximum), 0.0f, kMaxSpeedFov);
}

void Dynamics::Spring::step(float target, float rate) {
    const float offset = value - target, push = speed + rate * offset, fade = std::exp(-rate * kStep);
    value = target + (offset + push * kStep) * fade;
    speed = (speed - rate * push * kStep) * fade;
    // End at the target itself, so that a camera at rest is exactly the original's.
    if (std::fabs(value - target) < kLeastMotion && std::fabs(speed) < kLeastMotion) {
        value = target;
        speed = 0.0f;
    }
}

void Dynamics::step(const LamboVehicleTelemetry* car, const DynamicsSettings& settings) {
    const bool moved = car && (!started_ || car->update != update_);
    float drift = 0.0f, turn = 0.0f, speed = 0.0f, rough = 0.0f, impulse = 0.0f;
    if (car) {
        speed = static_cast<float>(car->speed);
        drift = finite(car->side_speed);
        turn = finite(car->yaw_rate) * finite(car->forward_speed);
        int off_road = 0, grounded = 0;
        for (const LamboWheelTelemetry& wheel : car->wheel) {
            grounded += wheel.grounded != 0;
            off_road += wheel.grounded != 0 && wheel.surface != 0;
        }
        rough = kRoughGround * static_cast<float>(off_road) / 4.0f * std::clamp(speed / kRoughGroundSpeed, 0.0f, 1.0f);
        if (moved) {
            const float forward = finite(car->forward_speed);
            if (started_) acceleration_ += (forward - forward_speed_ - acceleration_) * kAccelerationShare;
            if (std::fabs(acceleration_) < kLeastAcceleration) acceleration_ = 0.0f;
            if (started_ && car->gear > gear_ && gear_ > 0) pull_.speed += kShiftKick;
            if (car->wall_corners != 0) impulse = finite(car->wall_impact) / kWallImpactFull;
            if (grounded != 0 && airborne_ >= kLeastAirborne) impulse = std::max(impulse, -fall_speed_ / kLandingFull);
            airborne_ = grounded == 0 ? airborne_ + 1 : 0;
            forward_speed_ = forward;
            fall_speed_ = finite(car->vertical_speed);
            gear_ = car->gear;
            update_ = car->update;
            started_ = true;
        }
    } else {
        acceleration_ = 0.0f;
        started_ = false;
        airborne_ = 0;
    }

    fov_.step(speed_fov(speed, settings.speed_fov), kFovRate);
    if (!(settings.speed_fov > 0.0f)) fov_ = {};
    motion_.fov = std::clamp(fov_.value, 0.0f, kMaxSpeedFov);

    if (settings.chase) {
        const float pull = acceleration_ * (acceleration_ > 0.0f ? kPullForAcceleration : kPullForBraking);
        pull_.step(std::clamp(pull, kMinPull, kMaxPull), kPullRate);
        // The camera is slow to follow a turn or a slide, so it stays on the side the car came from.
        sway_.step(std::clamp(-drift * kSwayForDrift - turn * kSwayForTurn, -kMaxSway, kMaxSway), kSwayRate);
        roll_.step(std::clamp(turn * kRollForTurn, -kMaxRoll, kMaxRoll), kRollRate);
    } else {
        pull_ = sway_ = roll_ = {};
    }
    motion_.pull = std::clamp(pull_.value, kMinPull, kMaxPull);
    motion_.sway = sway_.value;
    motion_.roll = roll_.value;

    // The strength falls with the square of the time left, and is 0 at the end.
    if (shake_left_ > 0) --shake_left_;
    const float left = static_cast<float>(shake_left_) / kShakeUpdates;
    float strength = shake_strength_ * left * left;
    impulse = std::clamp(impulse, 0.0f, 1.0f);
    if (impulse > strength) {
        shake_strength_ = strength = impulse;
        shake_left_ = kShakeUpdates;
    }
    strength = std::max(strength, rough) * std::clamp(finite(settings.shake), 0.0f, 1.0f) * kMaxShake;
    ++noise_;
    motion_.shake_x = strength > 0.0f ? strength * noise(noise_, 1) : 0.0f;
    motion_.shake_y = strength > 0.0f ? strength * noise(noise_, 2) : 0.0f;
}

} // namespace lambo::camera
