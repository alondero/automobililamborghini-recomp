#include "lambo_haptics.h"

#include <algorithm>
#include <cmath>

#include "lambo_log.h"

namespace lambo::haptics {
namespace {

// Tuning. No controller was used for it; see docs/force-feedback.md.
constexpr float kLeastSpeed = 10.0f;        // km/h
constexpr float kPulseSeconds = 0.12f;      // a lockup beats like anti-lock brakes
constexpr float kLeastLockup = 0.5f;
constexpr float kLeastSpin = 0.2f, kFullSpin = 5.0f; // the game counts spin from 0 to 10
constexpr float kShiftSeconds = 0.08f;

float share(float value) { return std::isfinite(value) ? std::clamp(value, 0.0f, 1.0f) : 0.0f; }

// Bytes of the report, from DS5EffectsState_t in SDL's SDL_hidapi_ps5.c, and the
// trigger effects from its testgamecontroller.c.
constexpr std::size_t kChanged = 0, kRight = 10, kLeft = 21;
constexpr std::uint8_t kChangeRight = 0x04, kChangeLeft = 0x08;
constexpr std::uint8_t kEffectOff = 0x05, kEffectResist = 0x01, kEffectVibrate = 0x06;

void resist(DualSensePacket& packet, std::size_t at, std::uint8_t start, float force) {
    packet[at] = kEffectResist;
    packet[at + 1] = start;
    packet[at + 2] = std::uint8_t(std::lround(share(force) * 255));
}
void vibrate(DualSensePacket& packet, std::size_t at, std::uint8_t hertz, float force, std::uint8_t start) {
    packet[at] = kEffectVibrate;
    packet[at + 1] = hertz;
    packet[at + 2] = std::uint8_t(std::lround(share(force) * 63));
    packet[at + 3] = start;
}
// Few steps, so that a moving pedal does not send a report every frame.
float step_of(float value, float steps) { return std::round(share(value) * steps) / steps; }

} // namespace

Triggers Feel::step(const LamboVehicleTelemetry* car, float seconds) {
    if (!car) {
        *this = {};
        return {};
    }
    seconds = std::isfinite(seconds) ? std::clamp(seconds, 0.0f, 0.1f) : 0.0f;
    Triggers triggers;
    triggers.driving = true;
    triggers.brake = share(car->brake);

    bool locked = false;
    float slip = 0.0f, spin = 0.0f;
    const bool moving = std::abs(float(car->speed)) >= kLeastSpeed;
    for (int i = 0; i < 4; ++i) {
        const LamboWheelTelemetry& wheel = car->wheel[i];
        if (!wheel.grounded) continue;
        if (triggers.brake >= 1.0f && moving && wheel.roll_rate < kLockRate) {
            locked = true;
            slip = std::max(slip, share(wheel.slip));
        }
        if (i >= 2) spin = std::max(spin, share(wheel.spin / kFullSpin));
    }
    pulse_ = locked ? std::fmod(pulse_ + seconds, kPulseSeconds) : 0.0f;
    if (locked && pulse_ < kPulseSeconds / 2) triggers.left = std::max(kLeastLockup, slip);
    if (spin > 0.0f) triggers.right = std::max(kLeastSpin, spin);

    shift_left_ = std::max(0.0f, shift_left_ - seconds);
    if (driving_ && car->gear != gear_ && car->gear != 0) shift_left_ = kShiftSeconds;
    gear_ = car->gear;
    driving_ = true;
    triggers.shift = shift_left_ > 0.0f;
    return triggers;
}

DualSensePacket dualsense_packet(const Triggers& triggers, float strength) {
    DualSensePacket packet{};
    packet[kChanged] = kChangeRight | kChangeLeft;
    packet[kLeft] = packet[kRight] = kEffectOff;
    strength = share(strength);
    if (!triggers.driving || strength == 0.0f) return packet;
    // The brake stiffens the further it is pressed, and shakes when the wheels lock.
    if (triggers.left > 0.0f) vibrate(packet, kLeft, 20, step_of(triggers.left, 8) * strength, 30);
    else resist(packet, kLeft, 20, (0.2f + 0.6f * step_of(triggers.brake, 8)) * strength);
    if (triggers.shift) vibrate(packet, kRight, 40, strength, 0);
    else if (triggers.right > 0.0f) vibrate(packet, kRight, 30, step_of(triggers.right, 8) * strength, 30);
    return packet;
}

bool is_dualsense(std::uint16_t vendor, std::uint16_t product) {
    return vendor == 0x054C && (product == 0x0CE6 || product == 0x0DF2); // DualSense, DualSense Edge
}

void Output::drive(SDL_GameController* controller, Pad& pad, const Triggers& triggers,
                   const Settings& settings, Uint32 now) {
    const float strength = share(settings.strength);
    const auto level = [&](float value) {
        return settings.rumble ? Uint16(std::lround(share(value) * strength * 0xFFFF)) : Uint16(0);
    };
    const Uint16 left = level(triggers.left), right = level(triggers.right);
    if (!pad.no_rumble && (left != pad.left || right != pad.right || ((left || right) && now - pad.rumbled >= kRenewMs))) {
        // A short length: the motors stop by themselves if the game hangs.
        if (SDL_GameControllerRumbleTriggers(controller, left, right, kRumbleMs) != 0) {
            pad.no_rumble = true;
        } else {
            pad.left = left;
            pad.right = right;
            pad.rumbled = now;
        }
    }
    if (pad.no_adaptive) return;
    const DualSensePacket packet = dualsense_packet(settings.adaptive ? triggers : Triggers{}, strength);
    if (packet == pad.sent) return;
    if (!is_dualsense(SDL_GameControllerGetVendor(controller), SDL_GameControllerGetProduct(controller)) ||
        SDL_GameControllerSendEffect(controller, packet.data(), int(packet.size())) != 0) {
        pad.no_adaptive = true;
        return;
    }
    pad.sent = packet;
}

void Output::apply(std::span<SDL_GameController* const> controllers, const Triggers& triggers,
                   const Settings& settings, Uint32 now) {
    const auto id_of = [](SDL_GameController* controller) {
        return SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controller));
    };
    // A controller that went to another player must not keep its last effect.
    for (auto it = pads_.begin(); it != pads_.end();) {
        SDL_GameController* controller = SDL_GameControllerFromInstanceID(it->first);
        const bool used = std::any_of(controllers.begin(), controllers.end(),
                                      [&](SDL_GameController* wanted) { return id_of(wanted) == it->first; });
        if (used) { ++it; continue; }
        if (controller && SDL_GameControllerGetAttached(controller)) drive(controller, it->second, {}, {}, now);
        it = pads_.erase(it);
    }
    for (SDL_GameController* controller : controllers) drive(controller, pads_[id_of(controller)], triggers, settings, now);
}

void Output::close() { apply({}, {}, {}, 0); }

} // namespace lambo::haptics
