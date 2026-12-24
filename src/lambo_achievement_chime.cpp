// SPDX-License-Identifier: GPL-3.0-or-later
#include "lambo_achievement_chime.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <numbers>

namespace lambo::achievements::chime {
namespace {
struct Note { double start, hertz, gain; };
// G5, C6, E6, then a held G6.
constexpr Note notes[] = {{0.00, 783.99, 0.7}, {0.09, 1046.50, 0.7}, {0.18, 1318.51, 0.7}, {0.27, 1567.98, 1.0}};
struct Partial { double ratio, gain, decay; };
// A small bell: the upper partials are inharmonic and fade first.
constexpr Partial partials[] = {{1.0, 1.0, 3.2}, {2.0, 0.35, 5.0}, {2.76, 0.18, 9.0}, {5.40, 0.06, 16.0}};
constexpr double length = 1.8;
constexpr double attack = 0.004;
constexpr double release = 0.1;
constexpr double level = 0.16 * 32767.0;

std::atomic<unsigned> requested{0};

double sample(double time) {
    double value = 0;
    for (const Note& note : notes) {
        const double t = time - note.start;
        if (t < 0) continue;
        double tone = 0;
        for (const Partial& partial : partials)
            tone += partial.gain * std::exp(-partial.decay * t) *
                std::sin(2.0 * std::numbers::pi * note.hertz * partial.ratio * t);
        value += note.gain * std::min(1.0, t / attack) * tone;
    }
    return value * std::min(1.0, (length - time) / release);
}
}

void play() { requested.fetch_add(1, std::memory_order_release); }

void mix(int16_t* stereo, size_t frames, uint32_t rate) {
    static unsigned heard = 0;
    static double time = length;
    if (const unsigned latest = requested.load(std::memory_order_acquire); latest != heard) {
        heard = latest;
        time = 0;
    }
    if (rate == 0) return;
    for (size_t i = 0; i < frames && time < length; ++i, time += 1.0 / rate) {
        const int value = int(std::lround(level * sample(time)));
        for (int16_t* out = stereo + 2 * i; out != stereo + 2 * i + 2; ++out)
            *out = int16_t(std::clamp(int(*out) + value, -32768, 32767));
    }
}

} // namespace lambo::achievements::chime
