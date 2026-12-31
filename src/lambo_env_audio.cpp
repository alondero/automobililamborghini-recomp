// SPDX-License-Identifier: GPL-3.0-or-later
#include "lambo_env_audio.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <numbers>

namespace lambo::env_audio {
namespace {
constexpr float kTau = 2 * std::numbers::pi_v<float>;
constexpr float kFull = 32767.0f;
// Lengths without common factors keep the echo from ringing at one note.
constexpr float kLineSeconds[] = {0.0297f, 0.0371f, 0.0411f, 0.0437f, 0.0533f, 0.0617f, 0.0671f, 0.0743f};
// First echoes from the walls and the roof, left and right in turn.
constexpr float kTapSeconds[] = {0.0113f, 0.0157f, 0.0221f, 0.0283f, 0.0367f, 0.0449f};
constexpr float kTapLevel[] = {0.62f, 0.55f, 0.45f, 0.40f, 0.30f, 0.26f};
constexpr float kDecaySeconds = 1.9f; // to a thousandth
constexpr float kKerbMetres = 0.45f;  // between two ribs
constexpr float kLevel = 0.28f;       // a car at 300 km/h is about as loud as its engine

float clean(float value, float low, float high) { return std::isfinite(value) ? std::clamp(value, low, high) : low; }
float smooth(float value, float from, float to) {
    const float t = std::clamp((value - from) / (to - from), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}
float pole(float hertz, float rate) { return 1 - std::exp(-kTau * std::min(hertz, 0.45f * rate) / rate); }
float white(std::uint32_t& state) {
    state ^= state << 13; state ^= state >> 17; state ^= state << 5;
    return float(std::int32_t(state)) / 2147483648.0f;
}
std::int16_t add(std::int16_t sample, float value) {
    return std::int16_t(std::lround(std::clamp(float(sample) + value * kFull, -32768.0f, 32767.0f)));
}

std::mutex scene_mutex;
Scene scene;
} // namespace

void Synth::Resonator::tune(float hertz, float sharpness, float rate) {
    const float w = kTau * std::clamp(hertz, 20.0f, 0.45f * rate) / rate, alpha = std::sin(w) / (2 * sharpness);
    b0 = alpha / (1 + alpha);
    a1 = -2 * std::cos(w) / (1 + alpha);
    a2 = (1 - alpha) / (1 + alpha);
}
float Synth::Resonator::run(float x) {
    const float y = b0 * (x - x2) - a1 * y1 - a2 * y2;
    x2 = x1; x1 = x; y2 = y1; y1 = y;
    return y;
}

void Synth::prepare(std::uint32_t rate) {
    *this = {};
    rate_ = rate;
    for (std::size_t i = 0; i < kLines; ++i) {
        lengths_[i] = std::clamp<std::size_t>(std::size_t(kLineSeconds[i] * float(rate)), 1, kLongest - 1);
        feedback_[i] = std::pow(10.0f, -3.0f * (float(lengths_[i]) / float(rate)) / kDecaySeconds);
    }
    for (std::size_t i = 0; i < taps_.size(); ++i)
        taps_[i] = std::min(std::size_t(kTapSeconds[i] * float(rate)), kEarly - 1);
    damping_ = pole(3200, float(rate));
    for (std::size_t i = 0; i < voices_.size(); ++i) voices_[i].noise = 0x9E3779B9u * std::uint32_t(i + 1);
}

// Eight delay lines feed each other through a matrix that loses nothing; the walls take the treble.
float Synth::echo(float in, float& right) {
    early_[at_ % kEarly] = in;
    float left = 0, sum = 0;
    right = 0;
    for (std::size_t i = 0; i < taps_.size(); ++i)
        (i & 1 ? right : left) += kTapLevel[i] * early_[(at_ + kEarly - taps_[i]) % kEarly];
    std::array<float, kLines> out;
    for (std::size_t i = 0; i < kLines; ++i) {
        damped_[i] += damping_ * (lines_[i][(at_ + kLongest - lengths_[i]) % kLongest] - damped_[i]);
        out[i] = damped_[i] * feedback_[i];
        sum += out[i];
    }
    for (std::size_t i = 0; i < kLines; ++i) {
        lines_[i][at_ % kLongest] = in * (i & 2 ? -0.35f : 0.35f) + out[i] - sum * (2.0f / kLines);
        (i & 1 ? right : left) += out[i] * (i & 4 ? -0.55f : 0.55f);
    }
    ++at_;
    return left;
}

void Synth::mix(std::int16_t* stereo, const std::int16_t* echoed, std::size_t frames, std::uint32_t rate, const Scene& now) {
    if (!stereo || rate < 8000 || rate > 96000) return;
    if (rate_ != rate) prepare(rate);
    const int count = std::clamp(now.count, 0, int(kCars));
    const float gain = clean(now.gain, 0, 1);
    float inside = 0;
    for (int i = 0; i < count; ++i) inside += now.cars[std::size_t(i)].tunnel ? 1.0f / float(count) : 0;
    if (!now.reverb) inside = 0;
    // The levels follow the game's thirty updates a second without steps.
    const float slew = 1 - std::exp(-1.0f / (0.05f * float(rate))), quick = 1 - std::exp(-1.0f / (0.018f * float(rate)));
    const float enter = 1 - std::exp(-1.0f / (0.12f * float(rate)));
    const float low = pole(70, float(rate)), low2 = pole(160, float(rate)), high = pole(3000, float(rate)), drift = pole(9, float(rate));
    const float share = count ? 1 / std::sqrt(float(count)) : 0;

    for (std::size_t n = 0; n < frames; ++n, ++clock_) {
        float left = 0, right = 0;
        for (int i = 0; i < int(kCars); ++i) {
            Voice& v = voices_[std::size_t(i)];
            const Car car = i < count ? now.cars[std::size_t(i)] : Car{0, 0, 1, 0, false, false};
            const float speed = clean(car.speed, 0, 400), slip = clean(car.slip, 0, 1), ground = clean(car.ground, 0, 1);
            const float asphalt = clean(car.asphalt, 0, 1), fast = std::min(speed / 280, 1.0f), moving = smooth(speed, 5, 60);
            const bool on = gain > 0 && i < count;
            const auto approach = [&](float& level, float target, float rate_of_change) { level += ((on ? target : 0) - level) * rate_of_change; };
            approach(v.speed, speed, slew);
            approach(v.wind, 0.085f * std::pow(std::max(speed - 60, 0.0f) / 240, 2.0f) * (1 + 0.8f * smooth(speed, 140, 220)), slew);
            approach(v.road, ground * moving * (0.05f + 0.11f * fast) * (1.6f - 0.6f * asphalt), slew);
            approach(v.kerb, car.kerb ? ground * smooth(speed, 10, 70) * 0.16f : 0, quick);
            const float grip_lost = smooth(slip, 0.55f, 0.95f) * smooth(speed, 12, 55) * ground * asphalt;
            approach(v.squeal, grip_lost * (now.wet ? 0.06f : 0.30f), quick);
            approach(v.scrub, smooth(slip, 0.10f, 0.70f) * moving * ground * (0.045f + 0.05f * fast), quick);
            approach(v.spray, now.wet ? ground * smooth(speed, 15, 200) * 0.085f : 0, slew);
            if (v.wind + v.road + v.kerb + v.squeal + v.scrub + v.spray < 1e-6f) continue;

            // Slow parts of the sound, on the synth's own clock so that buffer sizes cannot change it.
            if ((clock_ & 63) == 0) {
                if ((clock_ & 4095) == 0) v.gust_target = white(v.noise);
                v.gust += 0.05f * (v.gust_target - v.gust);
                v.breeze.tune(260 + 2.6f * v.speed + 70 * v.gust, 0.8f, float(rate));
                v.whistle.tune(900 + 5.5f * v.speed + 160 * v.gust, 2.5f, float(rate));
                const float note = 760 + 1.1f * v.speed + 60 * v.gust;
                v.squeal_a.tune(note, 9, float(rate));
                v.squeal_b.tune(note * 2.03f, 12, float(rate));
                v.scrub_band.tune(420 + 1.5f * v.speed, 1.1f, float(rate));
            }
            const float hiss = white(v.noise);
            v.low += low * (hiss - v.low);
            v.low2 += low2 * (v.low - v.low2);
            v.hiss += high * (hiss - v.hiss);
            v.wander += drift * (hiss - v.wander);

            float value = v.wind * (1 + 0.25f * v.gust) * (3.2f * v.breeze.run(hiss) + 1.3f * v.whistle.run(hiss));
            value += v.road * (7.5f * v.low2 + 0.35f * v.hiss);
            // A tire sticks and lets go many hundred times a second: a rough, unsteady note.
            v.squeal_phase += (760 + 1.1 * v.speed + 60 * v.gust) * (1 + 0.9 * v.wander) / rate;
            v.squeal_phase -= std::floor(v.squeal_phase);
            const float saw = 2 * float(v.squeal_phase) - 1;
            value += v.squeal * (0.9f * v.squeal_a.run(saw + 0.9f * hiss) + 0.55f * v.squeal_b.run(saw + 0.5f * hiss) * 1.4f);
            value += v.scrub * 2.4f * v.scrub_band.run(hiss);
            value += v.spray * (hiss - v.hiss);
            v.kerb_phase += v.speed / 3.6 / kKerbMetres / rate;
            v.kerb_phase -= std::floor(v.kerb_phase);
            const float rib = float(v.kerb_phase);
            value += v.kerb * (std::exp(-7 * rib) * std::sin(kTau * 2.2f * rib) * 1.5f + std::exp(-12 * rib) * v.hiss);

            // Each car has its own place in the picture's width, as far as there are several.
            const float place = count > 1 ? (i & 1 ? 0.64f : 0.36f) : 0.5f;
            left += value * std::sqrt(1 - place) * 1.414f * share;
            right += value * std::sqrt(place) * 1.414f * share;
        }
        left *= gain * kLevel;
        right *= gain * kLevel;
        tunnel_ += (inside - tunnel_) * enter;
        if (tunnel_ < 1e-5f && inside == 0) tunnel_ = 0;
        const float outside = echoed ? (float(echoed[2 * n]) + float(echoed[2 * n + 1])) / (2 * kFull) : 0;
        float back_right = 0;
        // Only what sounds inside goes in, so the echo dies away by itself at the exit.
        const float back_left = echo((outside + 0.5f * (left + right)) * tunnel_, back_right);
        if (tunnel_ > 0 || std::abs(back_left) + std::abs(back_right) > 1e-6f) {
            left += 0.55f * back_left;
            right += 0.55f * back_right;
        }
        if (left != 0) stereo[2 * n] = add(stereo[2 * n], left);
        if (right != 0) stereo[2 * n + 1] = add(stereo[2 * n + 1], right);
    }
}

void publish(const Scene& next) {
    std::lock_guard lock(scene_mutex);
    scene = next;
}
Scene latest() {
    std::lock_guard lock(scene_mutex);
    return scene;
}

} // namespace lambo::env_audio
