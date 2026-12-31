#include "lambo_weather.h"

#include <algorithm>
#include <cmath>

namespace lambo::weather {
namespace {
constexpr int kChampionship = 3, kDemo = 4;
// Wet and night are the Japanese cartridge's own values: docs/jp-weather.md.
constexpr Fog kWet{930, 999, 64, 64, 70}, kNight{850, 999, 7, 7, 11};
constexpr Fog kSunset{988, 1000, 158, 92, 54}, kWetNight{830, 999, 10, 11, 15};
constexpr float kSunsetLight[3] = {1.08f, 0.80f, 0.60f}, kNightLight[3] = {0.16f, 0.19f, 0.29f};

// Parts of a changing race.
constexpr float kDayEnds = 0.20f, kSunsetFull = 0.50f, kDuskBegins = 0.60f, kNightBegins = 0.85f;

float ramp(float value, float from, float to) {
    const float t = std::clamp((value - from) / (to - from), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}
int between(int a, int b, float share) { return a + int(std::lround(float(b - a) * share)); }
Fog mix(const Fog& a, const Fog& b, float share) {
    return {between(a.near_plane, b.near_plane, share), between(a.far_plane, b.far_plane, share),
            between(a.red, b.red, share), between(a.green, b.green, share), between(a.blue, b.blue, share)};
}
// How far the day has gone to evening. Darkness goes over it, so warm is a share of the rest.
float evening(const State& state) {
    return state.dark < 1 ? std::clamp(state.warm / (1 - state.dark), 0.0f, 1.0f) : 1.0f;
}
} // namespace

Choice resolve(const Settings& settings, int race_mode, int players, int round) {
    if (race_mode < 0 || race_mode >= kDemo || players < 1 || players > 4) return Choice::Original;
    if (race_mode != kChampionship) return settings.race;
    if (round < 1 || round > kRounds) return Choice::Original;
    const RoundChoice own = settings.rounds[std::size_t(round - 1)];
    return own == RoundChoice::Same ? settings.race : Choice(int(own) - 1);
}

State state_of(Choice choice, float race_done) {
    switch (choice) {
    case Choice::Sunset: return {1, 0, false};
    case Choice::Night: return {0, 1, false};
    case Choice::Wet: return {0, 0, true};
    case Choice::WetNight: return {0, 1, true};
    case Choice::Changing: {
        const float done = std::isfinite(race_done) ? race_done : 0.0f;
        const float dark = ramp(done, kDuskBegins, kNightBegins);
        return {ramp(done, kDayEnds, kSunsetFull) * (1 - dark), dark, false};
    }
    default: return {};
    }
}

Fog fog(const Fog& track, const State& state) {
    if (state.wet) return mix(kWet, kWetNight, state.dark);
    return mix(mix(track, kSunset, evening(state)), kNight, state.dark);
}

SkyMix sky(const State& state) {
    const Sky day = state.wet ? Sky::Storm : Sky::Day;
    if (state.dark >= 1) return {Sky::Night, Sky::Night, 0};
    if (state.dark > 0) return {state.warm > 0 ? Sky::Sunset : day, Sky::Night, state.dark};
    if (state.warm >= 1) return {Sky::Sunset, Sky::Sunset, 0};
    return {day, Sky::Sunset, state.warm};
}

float sun_height(const State& state) { return 1 - 0.68f * evening(state); }

Light light(const State& state) {
    Light result{state.warm > 0 || state.dark > 0, {}, state.dark};
    for (std::size_t c = 0; c < 3; ++c) {
        const float lit = 1 + (kSunsetLight[c] - 1) * evening(state);
        result.ambient[c] = state.dark >= 1 ? kNightLight[c] : lit + (kNightLight[c] - lit) * state.dark;
    }
    return result;
}

float ai_turn_speed(float authored, const State& state) {
    if (authored == 290 || authored == 220) return state.wet ? 220.0f : 290.0f;
    if (authored == 240 || authored == 180) return state.wet ? 180.0f : 240.0f;
    return authored;
}

int ai_mistake_ticks(int authored, const State& state) {
    if (authored == 40 || authored == 20) return state.wet ? 20 : 40;
    if (authored == 25 || authored == 12) return state.wet ? 12 : 25;
    return authored;
}

std::uint32_t rain_word(const Rain& rain, const State& state) {
    if (!state.wet) return 0;
    return std::uint32_t(rain.style) | std::uint32_t(std::clamp(rain.percent, 0, 100)) << 8 | (rain.droplets ? 1u << 16 : 0u);
}

} // namespace lambo::weather
