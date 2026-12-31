// SPDX-License-Identifier: GPL-3.0-or-later
#include "lambo_sound.h"
#include "lambo_achievement_chime.h"
#include "lambo_engine_audio.h"
#include "lambo_env_audio.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

namespace lambo::sound {
namespace {
std::atomic<float> main_level{1}, engine_level{1};
std::atomic<bool> music_silent{false};
std::atomic<float> echo_level{0};
std::atomic<Mixer> music{nullptr};

std::int16_t held(float value) { return std::int16_t(std::lround(std::clamp(value, -32768.0f, 32767.0f))); }
float share(float value) { return std::isfinite(value) ? std::clamp(value, 0.0f, 1.0f) : 1.0f; }
}

void set_levels(const Levels& levels) {
    main_level.store(share(levels.main));
    engine_level.store(share(levels.engine));
}
Levels levels() { return {main_level.load(), engine_level.load()}; }
void set_music(Mixer mixer) { music.store(mixer); }
float tunnel_echo() { return echo_level.load(); }
void set_game_music_silent(bool silent) { music_silent.store(silent); }

void add_to_game(std::int16_t* stereo, std::size_t frames, std::uint32_t rate, std::uint64_t generation) {
    static thread_local env_audio::Synth surroundings;
    static thread_local bool sounding = false;
    static thread_local float engine_now = 1;
    const env_audio::Scene scene = env_audio::latest();
    const float engine = engine_level.load();
    // The echo outlives the scene that made it.
    if (scene.count) sounding = true;
    else if (sounding && surroundings.tunnel() == 0) sounding = false;
    if (!sounding && engine == 1 && engine_now == 1) {
        engine_audio::mix(stereo, frames, rate, generation);
    } else {
        static thread_local std::vector<std::int16_t> engines, echoed;
        engines.assign(frames * 2, 0);
        engine_audio::mix(engines.data(), frames, rate, generation);
        const float step = frames ? (engine - engine_now) / float(frames) : 0;
        const bool all = music_silent.load();
        echoed.resize(frames * 2);
        for (std::size_t i = 0; i < frames * 2; ++i) {
            const float own = float(engines[i]) * (engine_now + step * float(i / 2 + 1));
            echoed[i] = held(own + (all ? float(stereo[i]) : 0.0f));
            stereo[i] = held(float(stereo[i]) + own);
        }
        engine_now = engine;
        if (sounding) surroundings.mix(stereo, echoed.data(), frames, rate, scene);
        echo_level.store(surroundings.tunnel());
    }
    achievements::chime::mix(stereo, frames, rate);
}

void finish(std::int16_t* stereo, std::size_t frames, std::uint32_t rate) {
    static thread_local float now = 1;
    if (const Mixer mixer = music.load()) mixer(stereo, frames, rate);
    const float target = main_level.load();
    if (target == 1 && now == 1) return;
    const float step = frames ? (target - now) / float(frames) : 0;
    for (std::size_t i = 0; i < frames * 2; ++i) stereo[i] = held(float(stereo[i]) * (now + step * float(i / 2 + 1)));
    now = target;
}

} // namespace lambo::sound
