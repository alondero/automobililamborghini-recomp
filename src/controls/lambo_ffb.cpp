#include "lambo_ffb.h"

#include <algorithm>
#include <cmath>

#include "lambo_log.h"

namespace lambo::ffb {
namespace {

constexpr float kDegrees = 57.29578f;
// Tuning. No steering wheel was used for it; see docs/force-feedback.md.
constexpr float kPeakSlip = 3.0f;           // degrees; steady cornering in the game is 2 to 3
constexpr float kLostPull = 0.8f;           // share of the pull that a sliding front loses
constexpr float kPullStart = 5.0f, kPullFull = 60.0f, kPullFast = 200.0f; // km/h
constexpr float kMaxLoad = 1.5f;
constexpr float kTorqueSeconds = 0.04f;     // smooths the 30 samples a second
constexpr float kKerb = 0.25f, kOffRoad = 0.4f, kRoughSpeed = 160.0f;
constexpr int kKerbMs = 40, kOffRoadMs = 70, kJoltMs = 50;
constexpr float kJoltSeconds = 0.12f, kLeastJolt = 0.02f;
constexpr float kWallImpactFull = 60.0f;    // world units per update, as the camera shake

float finite(float value) { return std::isfinite(value) ? value : 0.0f; }
float share(float value) { return std::clamp(finite(value), 0.0f, 1.0f); }

// The front tires turn themselves toward the way that the car travels. The pull
// grows with the angle between the two, and goes light when the tires let go.
float aligning(const LamboVehicleTelemetry& car) {
    const float forward = finite(car.forward_speed), speed = std::abs(float(car.speed));
    float load = 0.0f, slip = 0.0f;
    for (int i = 0; i < 2; ++i) {
        if (!car.wheel[i].grounded) continue;
        load += std::clamp(finite(car.wheel[i].load), 0.0f, kMaxLoad) / 2;
        slip = std::max(slip, share(car.wheel[i].slip));
    }
    if (forward <= 0.0f || load == 0.0f) return 0.0f;
    // Steering and side speed count in opposite directions: update_front_wheels() in
    // guest/vehicle_physics.c, side_speed in src/lambo_physics.cpp.
    const float angle = float(car.steering) + std::atan2(finite(car.side_speed), forward) * kDegrees;
    const float grip = 1.0f - kLostPull * slip * slip * (3.0f - 2.0f * slip);
    const float fast = std::clamp((speed - kPullStart) / (kPullFull - kPullStart), 0.0f, 1.0f) *
                       (0.5f + 0.5f * std::min(speed / kPullFast, 1.0f));
    return -std::tanh(angle / kPeakSlip) * load * grip * fast;
}

} // namespace

Force Feel::step(const LamboVehicleTelemetry* car, const Settings& settings, float seconds) {
    if (!car || !settings.enabled) {
        *this = {};
        return {};
    }
    seconds = std::clamp(finite(seconds), 0.0f, 0.1f);
    torque_ += (aligning(*car) - torque_) * (1.0f - std::exp(-seconds / kTorqueSeconds));

    jolt_ *= std::exp(-seconds / kJoltSeconds);
    if (!driving_ || car->update != update_) {
        if (car->wall_corners != 0) jolt_ = std::max(jolt_, share(car->wall_impact / kWallImpactFull));
        update_ = car->update;
        driving_ = true;
    }
    if (jolt_ < kLeastJolt) jolt_ = 0.0f;

    int ground = 0, asphalt = 0;
    for (const LamboWheelTelemetry& wheel : car->wheel) {
        ground += wheel.grounded != 0;
        asphalt += wheel.grounded != 0 && wheel.surface == 0;
    }
    // The game has no surface for kerbs: the wheels straddle the edge of the road.
    const bool kerb = asphalt > 0 && asphalt < ground, off_road = ground > 0 && asphalt == 0;
    const float rough = (kerb ? kKerb : off_road ? kOffRoad : 0.0f) *
                        std::min(std::abs(float(car->speed)) / kRoughSpeed, 1.0f);

    const float strength = share(settings.strength);
    Force force;
    const float dead = std::clamp(finite(settings.deadzone), 0.0f, kMaxDeadzone);
    const float pull = std::abs(torque_);
    // Starts at zero from the edge of the deadzone, so that the wheel does not jump.
    if (pull > dead) force.torque = std::copysign(std::min((pull - dead) / (1.0f - dead), 1.0f), torque_) * strength;
    force.vibration = std::max(jolt_, rough) * strength;
    force.period_ms = jolt_ > rough ? kJoltMs : kerb ? kKerbMs : kOffRoadMs;
    force.damping = share(settings.damping);
    if (strength == 0.0f) force.damping = 0.0f;
    return force;
}

void Wheel::apply(const Force& force, bool reverse, Uint32 now) {
    if (haptic_ && !SDL_JoystickGetAttached(joystick_)) {
        LAMBO_LOG_INFO("ffb", "steering wheel disconnected\n");
        release();
    }
    if (!force.any()) {
        stop();
        return;
    }
    if (!haptic_) find();
    if (!haptic_) return;

    const auto level = [](float value) { return Sint16(std::lround(std::clamp(finite(value), -1.0f, 1.0f) * 32767.0f)); };
    const auto moved = [](float a, float b) { return std::abs(a - b) >= 1.0f / 256; };
    const bool changed = !running_ || reverse != last_reverse_ || moved(force.torque, last_.torque) ||
        moved(force.vibration, last_.vibration) || moved(force.damping, last_.damping) ||
        force.period_ms != last_.period_ms;
    if (!changed && now - played_ < kRenewMs) return;

    SDL_HapticEffect effect{};
    effect.type = SDL_HAPTIC_CONSTANT;
    effect.constant.direction.type = SDL_HAPTIC_STEERING_AXIS;
    effect.constant.length = kForceMs;
    // SDL names the side that a force comes from, so a positive level pushes to the left.
    effect.constant.level = level(reverse ? force.torque : -force.torque);
    bool good = play(constant_, effect);
    if (sine_ >= 0) {
        effect = {};
        effect.type = SDL_HAPTIC_SINE;
        effect.periodic.direction.type = SDL_HAPTIC_STEERING_AXIS;
        effect.periodic.length = kForceMs;
        effect.periodic.period = Uint16(std::max(force.period_ms, 1));
        effect.periodic.magnitude = level(std::abs(force.vibration));
        good = play(sine_, effect) && good;
    }
    if (damper_ >= 0) {
        effect = {};
        effect.type = SDL_HAPTIC_DAMPER;
        effect.condition.direction.type = SDL_HAPTIC_STEERING_AXIS;
        effect.condition.length = kForceMs;
        for (int axis = 0; axis < 3; ++axis) {
            effect.condition.right_sat[axis] = effect.condition.left_sat[axis] = 0xFFFF;
            effect.condition.right_coeff[axis] = effect.condition.left_coeff[axis] = level(std::abs(force.damping));
        }
        good = play(damper_, effect) && good;
    }
    if (!good) {
        LAMBO_LOG_WARN("ffb", "the steering wheel refused a force: %s\n", SDL_GetError());
        rejected_.insert(SDL_JoystickInstanceID(joystick_));
        release();
        return;
    }
    last_ = force;
    last_reverse_ = reverse;
    running_ = true;
    played_ = now;
}

bool Wheel::play(int effect, SDL_HapticEffect& data) {
    return SDL_HapticUpdateEffect(haptic_, effect, &data) == 0 && SDL_HapticRunEffect(haptic_, effect, 1) == 0;
}

void Wheel::stop() {
    if (!running_) return;
    running_ = false;
    for (const int effect : {constant_, sine_, damper_})
        if (effect >= 0) SDL_HapticStopEffect(haptic_, effect);
}

void Wheel::close() {
    release();
    rejected_.clear();
    unavailable_ = false;
}

void Wheel::release() {
    if (haptic_) {
        stop();
        SDL_HapticClose(haptic_); // also destroys the effects
    }
    if (joystick_) SDL_JoystickClose(joystick_);
    haptic_ = nullptr;
    joystick_ = nullptr;
    constant_ = sine_ = damper_ = -1;
}

void Wheel::find() {
    if (unavailable_) return;
    if (!SDL_WasInit(SDL_INIT_HAPTIC) && SDL_InitSubSystem(SDL_INIT_HAPTIC) != 0) {
        LAMBO_LOG_WARN("ffb", "force feedback is not available: %s\n", SDL_GetError());
        unavailable_ = true;
        return;
    }
    // A known wheel first. SDL does not know every wheel, so then a device that it
    // cannot name; one with a mapping counts as a controller of unknown make.
    for (const bool known : {true, false}) {
        for (int i = 0; i < SDL_NumJoysticks(); ++i) {
            const SDL_JoystickType type = SDL_JoystickGetDeviceType(i);
            const bool unnamed = type == SDL_JOYSTICK_TYPE_UNKNOWN ||
                (type == SDL_JOYSTICK_TYPE_GAMECONTROLLER && SDL_GameControllerTypeForIndex(i) == SDL_CONTROLLER_TYPE_UNKNOWN);
            if (known ? type != SDL_JOYSTICK_TYPE_WHEEL : !unnamed) continue;
            const SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(i);
            if (rejected_.contains(id)) continue;
            if (try_open(i)) return;
            rejected_.insert(id);
        }
    }
}

bool Wheel::try_open(int device) {
    joystick_ = SDL_JoystickOpen(device);
    if (!joystick_) return false;
    if (SDL_JoystickIsHaptic(joystick_) == 1) haptic_ = SDL_HapticOpenFromJoystick(joystick_);
    if (!haptic_) {
        release();
        return false;
    }
    const unsigned able = SDL_HapticQuery(haptic_);
    const auto add = [&](Uint16 type) {
        if (!(able & type)) return -1;
        SDL_HapticEffect effect{};
        effect.type = type;
        effect.constant.direction.type = SDL_HAPTIC_STEERING_AXIS; // every type has it in this place
        if (type == SDL_HAPTIC_CONSTANT) effect.constant.length = kForceMs;
        else if (type == SDL_HAPTIC_SINE) { effect.periodic.length = kForceMs; effect.periodic.period = kKerbMs; }
        else effect.condition.length = kForceMs;
        return SDL_HapticNewEffect(haptic_, &effect);
    };
    constant_ = add(SDL_HAPTIC_CONSTANT);
    if (constant_ < 0) { // a gamepad's rumble motors, for example
        release();
        return false;
    }
    sine_ = add(SDL_HAPTIC_SINE);
    damper_ = add(SDL_HAPTIC_DAMPER);
    // The driver's own centring spring would fight the forces of the game.
    if (able & SDL_HAPTIC_AUTOCENTER) SDL_HapticSetAutocenter(haptic_, 0);
    if (able & SDL_HAPTIC_GAIN) SDL_HapticSetGain(haptic_, 100);
    const char* name = SDL_JoystickName(joystick_);
    LAMBO_LOG_INFO("ffb", "steering wheel: %s, vibration %s, damping %s\n", name ? name : "unnamed",
                   sine_ >= 0 ? "yes" : "no", damper_ >= 0 ? "yes" : "no");
    return true;
}

} // namespace lambo::ffb
