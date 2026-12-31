// SPDX-License-Identifier: GPL-3.0-or-later
#include "lambo_sound_runtime.h"

#include <algorithm>
#include <cmath>

#include "lambo_config.h"
#include "lambo_engine_audio.h"
#include "lambo_env_audio.h"
#include "lambo_guest_calls.h"
#include "lambo_log.h"
#include "lambo_music_stream.h"
#include "lambo_physics.h"
#include "lambo_race_field.h"
#include "lambo_sound.h"
#include "lambo_vehicle.h"
#include "lambo_weather.h"
#include "recomp.h"

namespace lambo::sound {
namespace {
namespace port = lambo::config;
constexpr std::uint32_t kEffectsVolume = 0x800A2BE2u, kSong = 0x800A2BE4u, kPauseMenu = 0x800CE808u, kCircuitNow = 0x800CE794u;
// The four players' sound of tires that slide on asphalt; docs/environment-audio.md.
constexpr int kFirstSkid = 66, kLastSkid = 69;

int half(std::uint8_t* rdram, std::uint32_t address) { return MEM_H(0, static_cast<gpr>(static_cast<std::int32_t>(address))); }

// Made on the first use and never destroyed: the audio thread may still be mixing at the end.
lambo::music::Player& player() {
    static auto* one = new lambo::music::Player;
    return *one;
}
// The song as the game wants it. Game thread only.
bool song_on = false;
int song_volume = 0;                 // the game's own, 0 to 32767
int sent = 0;                        // what the guest was told to use
bool replaced = false, wanted = false;

bool own_music() { return port::choice(port::Choice::CustomMusic) == 0; }

int for_guest() {
    if (replaced) return 0;
    const double level = port::volume(port::Volume::Music);
    return level == 1 ? song_volume : int(std::lround(song_volume * level));
}
void start_own(std::uint8_t* rdram) {
    wanted = own_music();
    replaced = false;
    if (wanted && song_volume > 0) {
        const int song = half(rdram, kSong), circuit = half(rdram, kCircuitNow);
        const int place = song <= 1 ? song : lambo::music::kCircuit + circuit;
        if (const auto entry = lambo::music::find(music_folder(), place)) {
            replaced = player().play(*entry);
            LAMBO_LOG_INFO("music", "%s: %s\n", lambo::music::place_name(place), replaced ? "own recording" : "refused; the game's song plays");
        }
    }
    set_game_music_silent(replaced);
}
void apply_gain() {
    // The game's loudest songs ask for the whole range.
    if (replaced) player().set_gain(float(song_volume) / 32767.0f * float(port::volume(port::Volume::Music)));
}
} // namespace

std::filesystem::path music_folder() { return port::graphics_config_path().parent_path() / "music"; }

bool replaces(int sound) {
    return sound >= kFirstSkid && sound <= kLastSkid && port::choice(port::Choice::EnvironmentSounds) == 1;
}

void tick(std::uint8_t* rdram) {
    set_levels({float(port::volume(port::Volume::Main)), float(port::volume(port::Volume::Engine))});
    lambo::engine_audio::set_pops(port::choice(port::Choice::ExhaustPops) == 1);

    env_audio::Scene scene;
    const bool racing = half(rdram, LAMBO_GUEST_GAME_STATE_ADDR) == 8, surroundings = port::choice(port::Choice::EnvironmentSounds) == 1;
    scene.reverb = port::choice(port::Choice::TunnelEcho) == 1;
    if (racing && (surroundings || scene.reverb) && half(rdram, kPauseMenu) == 0) {
        scene.wet = lambo::weather::now(rdram).state.wet;
        scene.gain = surroundings ? std::clamp(float(half(rdram, kEffectsVolume)) * 0.01f, 0.0f, 1.0f) * float(port::volume(port::Volume::Environment)) : 0;
        scene.count = std::clamp(half(rdram, LAMBO_GUEST_PLAYER_COUNT_ADDR), 0, int(env_audio::kCars));
        for (int i = 0; i < scene.count; ++i) {
            env_audio::Car& car = scene.cars[std::size_t(i)];
            car.tunnel = half(rdram, LAMBO_RACER_FIELD(i + 1, in_tunnel)) != 0;
            // Without a fresh sample, as in a pause of the race, the car is silent.
            const auto sample = lambo::physics::telemetry(i + 1);
            if (!sample) continue;
            car.speed = std::abs(float(sample->speed));
            int ground = 0, asphalt = 0;
            for (const LamboWheelTelemetry& wheel : sample->wheel) {
                ground += wheel.grounded != 0;
                asphalt += wheel.grounded != 0 && wheel.surface == 0;
                if (wheel.grounded) car.slip = std::max({car.slip, wheel.slip, std::clamp((wheel.spin - 0.6f) / 2.4f, 0.0f, 1.0f)});
            }
            car.ground = float(ground) / 4;
            car.asphalt = ground ? float(asphalt) / float(ground) : 1;
            car.kerb = asphalt > 0 && asphalt < ground; // the wheels straddle the edge of the road
        }
    }
    env_audio::publish(scene);
    static float noted = 0;
    if (const float echo = tunnel_echo(); std::abs(echo - noted) > 0.3f || ((echo == 0) != (noted == 0))) {
        noted = echo;
        LAMBO_LOG_INFO("sound", "tunnel_echo=%.2f\n", echo);
    }
}

} // namespace lambo::sound

// The guest's requests about its song: enum music_request of guest/host_presentation.h in a0
// and the volume in a1. Answers with the volume that the cartridge's song must use, 0 while a
// recording plays in its place.
extern "C" void lambo_music(uint8_t* rdram, recomp_context* ctx) {
    using namespace lambo::sound;
    enum { MUSIC_START, MUSIC_VOLUME, MUSIC_STOP };
    const int request = int32_t(ctx->r4);
    if (request == MUSIC_STOP) {
        if (replaced) player().stop();
        song_on = replaced = false;
        set_game_music_silent(false);
        ctx->r2 = 0;
        return;
    }
    song_volume = std::clamp(int(int16_t(ctx->r5)), 0, 32767);
    if (request == MUSIC_START) {
        song_on = true;
        set_music([](std::int16_t* stereo, std::size_t frames, std::uint32_t rate) { player().mix(stereo, frames, rate); });
        start_own(rdram);
    }
    apply_gain();
    sent = for_guest();
    ctx->r2 = sent;
}

// Once per game update: the song's new volume after a setting changed or a recording broke
// off, or -1 when it stays.
extern "C" void lambo_music_refresh(uint8_t* rdram, recomp_context* ctx) {
    using namespace lambo::sound;
    ctx->r2 = gpr(int32_t(-1));
    if (!song_on) return;
    if (own_music() != wanted) {
        if (replaced) player().stop();
        start_own(rdram);
    } else if (replaced && !player().playing()) {
        LAMBO_LOG_WARN("music", "the recording broke off; the game's song plays\n");
        replaced = false;
        set_game_music_silent(false);
    }
    apply_gain();
    if (const int now = for_guest(); now != sent) {
        sent = now;
        ctx->r2 = gpr(int32_t(now));
    }
}
