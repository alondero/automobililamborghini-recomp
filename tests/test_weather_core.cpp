// The choice of weather and what it does to the numbers of a race. No game memory.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

#include "lambo_weather.h"

using namespace lambo::weather;

namespace {
void require(bool condition, const char* what) {
    if (condition) return;
    std::fprintf(stderr, "FAIL %s\n", what);
    std::exit(1);
}
constexpr int kTimeTrial = 0, kArcade = 1, kSingle = 2, kChampionship = 3, kDemo = 4;
// Fog of the six circuits, docs/jp-weather.md, and of three- and four-player races.
constexpr Fog kTracks[] = {{995, 1000, 57, 48, 55}, {985, 1000, 5, 6, 12}, {975, 1000, 64, 64, 72}, {980, 1000, 4, 4, 16}};
bool bounded(const Fog& f) {
    const auto byte = [](int v) { return v >= 0 && v <= 255; };
    return f.near_plane >= 800 && f.near_plane < f.far_plane && f.far_plane <= 1000 && byte(f.red) && byte(f.green) && byte(f.blue);
}
int step(const Fog& a, const Fog& b) {
    int most = std::abs(a.near_plane - b.near_plane);
    for (int d : {a.far_plane - b.far_plane, a.red - b.red, a.green - b.green, a.blue - b.blue}) most = std::max(most, std::abs(d));
    return most;
}
}

int main() {
    Settings settings;
    for (int mode = kTimeTrial; mode <= kDemo; ++mode) for (int players = 1; players <= 4; ++players) for (int round = 0; round <= 13; ++round)
        require(resolve(settings, mode, players, round) == Choice::Original, "the default leaves every race alone");
    for (const Fog& track : kTracks) for (float done : {0.0f, 0.5f, 1.0f}) {
        const State state = state_of(Choice::Original, done);
        require(state == State{} && !light(state).changed && sky(state).below == Sky::Day && sky(state).share == 0 && sun_height(state) == 1,
                "original weather has no effects");
        require(fog(track, state) == track, "original fog is untouched");
    }

    settings.race = Choice::Wet;
    settings.rounds[0] = RoundChoice::Night;
    settings.rounds[11] = RoundChoice::Original;
    for (int players = 1; players <= 4; ++players) {
        for (int mode : {kTimeTrial, kArcade, kSingle}) require(resolve(settings, mode, players, 0) == Choice::Wet, "one choice for single races");
        require(resolve(settings, kChampionship, players, 1) == Choice::Night, "a round has its own weather");
        require(resolve(settings, kChampionship, players, 2) == Choice::Wet, "a round without one follows the race setting");
        require(resolve(settings, kChampionship, players, 12) == Choice::Original, "a round can keep the original weather");
        require(resolve(settings, kDemo, players, 1) == Choice::Original, "the demo keeps the original weather");
    }
    for (int round : {-1, 0, 13, 400}) require(resolve(settings, kChampionship, 1, round) == Choice::Original, "an unknown round is left alone");
    for (int mode : {-1, 5}) require(resolve(settings, mode, 1, 1) == Choice::Original, "an unknown mode is left alone");

    // Values of the Japanese cartridge, docs/jp-weather.md.
    for (const Fog& track : kTracks) {
        require(fog(track, state_of(Choice::Wet, 0)) == Fog{930, 999, 64, 64, 70}, "wet fog");
        require(fog(track, state_of(Choice::Night, 0)) == Fog{850, 999, 7, 7, 11}, "night fog");
        const Fog sunset = fog(track, state_of(Choice::Sunset, 0)), wet_night = fog(track, state_of(Choice::WetNight, 0));
        require(sunset.red > sunset.green && sunset.green > sunset.blue && sunset.red - sunset.blue > 60, "sunset fog is amber");
        require(wet_night.near_plane <= 850 && wet_night.red < 30, "a wet night is dark");
        for (int choice = 0; choice < int(Choice::Count); ++choice) for (int i = -10; i <= 110; ++i)
            require(bounded(fog(track, state_of(Choice(choice), float(i) / 100))), "fog stays in range");
    }
    require(bounded(fog(kTracks[0], state_of(Choice::Changing, NAN))), "a race without a length is safe");
    require(state_of(Choice::WetNight, 0) == State{0, 1, true} && state_of(Choice::Sunset, 0) == State{1, 0, false}, "a wet night is both");

    // Day, sunset, night, with nothing that jumps.
    require(state_of(Choice::Changing, 0) == State{}, "a changing race starts by day");
    require(state_of(Choice::Changing, 1) == state_of(Choice::Night, 0), "and ends at night");
    State before = state_of(Choice::Changing, 0);
    bool sunset = false;
    for (int i = 1; i <= 2000; ++i) {
        const State now = state_of(Choice::Changing, float(i) / 2000);
        for (const Fog& track : kTracks) require(step(fog(track, before), fog(track, now)) <= 2, "fog changes smoothly");
        const Light was = light(before), is = light(now);
        for (int c = 0; c < 3; ++c) require(std::fabs(is.ambient[c] - was.ambient[c]) < 0.01f, "the light changes smoothly");
        require(is.lamps >= was.lamps && is.lamps - was.lamps < 0.02f, "headlights fade in");
        require(std::fabs(sun_height(now) - sun_height(before)) < 0.01f, "the sun sinks smoothly");
        const SkyMix old_sky = sky(before), new_sky = sky(now);
        const auto amount = [](const SkyMix& mix, Sky wanted) {
            return (mix.below == wanted ? 1 - mix.share : 0) + (mix.share > 0 && mix.above == wanted ? mix.share : 0);
        };
        for (Sky one : {Sky::Day, Sky::Sunset, Sky::Night})
            require(std::fabs(amount(new_sky, one) - amount(old_sky, one)) < 0.02f, "one sky fades into the next");
        sunset = sunset || (now.warm > 0.99f && amount(new_sky, Sky::Sunset) > 0.99f);
        before = now;
    }
    require(sunset, "a changing race has a sunset");

    // Night has the light and lamps that it had as a mod, docs/jp-weather.md.
    const Light night = light(state_of(Choice::Night, 0)), low = light(state_of(Choice::Sunset, 0));
    require(night.changed && night.ambient == std::array{0.16f, 0.19f, 0.29f} && night.lamps == 1, "night light");
    require(low.changed && low.lamps == 0 && low.ambient[0] > low.ambient[1] && low.ambient[1] > low.ambient[2], "sunset light is warm");
    require(!light(state_of(Choice::Wet, 0)).changed, "rain by day keeps the light of the track");
    require(sky(state_of(Choice::Wet, 0)).below == Sky::Storm && sky(state_of(Choice::WetNight, 0)).below == Sky::Night, "wet skies");
    require(sun_height(state_of(Choice::Sunset, 0)) < 0.5f, "the evening sun is low");

    // Computer drivers, docs/jp-weather.md: novice and expert, dry and wet.
    const State wet = state_of(Choice::Wet, 0), dry = state_of(Choice::Night, 0);
    require(ai_turn_speed(290, wet) == 220 && ai_turn_speed(240, wet) == 180 && ai_turn_speed(290, dry) == 290 && ai_turn_speed(240, dry) == 240,
            "computer drivers brake earlier in the wet");
    require(ai_mistake_ticks(40, wet) == 20 && ai_mistake_ticks(25, wet) == 12 && ai_mistake_ticks(40, dry) == 40 && ai_mistake_ticks(25, dry) == 25,
            "and correct a mistake sooner");
    require(ai_throttle_cap(wet) == 60 && ai_throttle_cap(dry) == 100, "and turn around gently");
    // An old weather mod may have put its own values in the tables.
    require(ai_turn_speed(220, wet) == 220 && ai_turn_speed(180, dry) == 240 && ai_mistake_ticks(20, wet) == 20 && ai_mistake_ticks(12, dry) == 25,
            "the mod's values are not changed twice");
    require(ai_turn_speed(200, wet) == 200 && ai_mistake_ticks(33, wet) == 33, "unknown values are left alone");

    // The word that the rain producers read: style, percent and lens drops.
    settings.rain = {RainStyle::Modern, 100, true};
    require(rain_word(settings.rain, state_of(Choice::Wet, 0)) == (2u | 100u << 8 | 1u << 16), "modern rain");
    require(rain_word(settings.rain, state_of(Choice::Night, 0)) == 0, "a dry night has no rain");
    settings.rain = {RainStyle::Off, 70, true};
    require((rain_word(settings.rain, state_of(Choice::Wet, 0)) & 3u) == 0, "rain can be hidden");

    std::puts("PASS weather");
}
