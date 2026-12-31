// From the running race and the song that the game asks for to what the audio device gets:
// docs/environment-audio.md and docs/music.md.
#include "lambo_config.h"
#include "lambo_env_audio.h"
#include "lambo_guest_calls.h"
#include "lambo_physics.h"
#include "lambo_race_field.h"
#include "lambo_sound.h"
#include "lambo_sound_runtime.h"
#include "lambo_vehicle.h"
#include "lambo_weather.h"
#include "recomp.h"
#include "../guest/launch_request.h"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using lambo::config::Choice;
using lambo::config::Volume;

namespace {
std::array<int, std::size_t(Choice::Count)> choices{};
std::array<double, std::size_t(Volume::Count)> volumes{1, 1, 1, 1};
std::array<std::optional<LamboVehicleTelemetry>, 4> cars{};
bool wet = false;
fs::path folder;

void require(bool condition, const char* what) {
    if (condition) return;
    std::fprintf(stderr, "FAIL %s\n", what);
    std::exit(1);
}
void choose(Choice setting, int value) { choices[std::size_t(setting)] = value; }
void level(Volume which, double share) { volumes[std::size_t(which)] = share; }
}
namespace lambo::config {
int choice(Choice setting) { return choices[std::size_t(setting)]; }
double volume(Volume which) { return volumes[std::size_t(which)]; }
fs::path graphics_config_path() { return folder / "graphics.json"; }
}
namespace lambo::physics {
std::optional<LamboVehicleTelemetry> telemetry(int player) { return cars.at(std::size_t(player - 1)); }
}
namespace lambo::weather {
Now now(std::uint8_t*) { Now result{}; result.chosen = wet; result.state.wet = wet; return result; }
}

int main() {
    folder = fs::temp_directory_path() / ("lambo_sound_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(folder / "music");
    std::vector<std::uint8_t> memory(16 * 1024 * 1024);
    std::uint8_t* rdram = memory.data();
    const auto half = [&](std::uint32_t address) -> std::int16_t& { return MEM_H(0, static_cast<gpr>(std::int32_t(address))); };
    constexpr std::uint32_t kSong = 0x800A2BE4u, kCircuit = 0x800CE794u, kPause = 0x800CE808u, kEffects = 0x800A2BE2u;
    half(LAMBO_GUEST_GAME_STATE_ADDR) = 8;
    half(LAMBO_GUEST_PLAYER_COUNT_ADDR) = 1;
    half(kEffects) = 100;

    LamboVehicleTelemetry car{};
    car.speed = 180;
    for (auto& wheel : car.wheel) wheel.grounded = 1;
    cars[0] = car;
    using lambo::env_audio::latest;
    { // The original game by default: nothing sounds, and the sink leaves the samples alone.
        lambo::sound::tick(rdram);
        require(latest().count == 0, "no surroundings by default");
        std::vector<std::int16_t> pcm(2048);
        for (std::size_t i = 0; i < pcm.size(); ++i) pcm[i] = std::int16_t(int(i * 7919 % 60000) - 30000);
        const auto before = pcm;
        lambo::sound::add_to_game(pcm.data(), 1024, 22050, 1);
        lambo::sound::finish(pcm.data(), 1024, 48000);
        require(pcm == before, "the default leaves every sample as it was");
        require(!lambo::sound::replaces(66), "the cartridge squeals by default");
    }
    choose(Choice::EnvironmentSounds, 1);
    choose(Choice::TunnelEcho, 1);
    { // What the cars do reaches the scene.
        lambo::sound::tick(rdram);
        require(latest().count == 1 && latest().cars[0].speed == 180 && latest().cars[0].ground == 1 && latest().cars[0].asphalt == 1 &&
                !latest().cars[0].kerb && !latest().cars[0].tunnel && latest().cars[0].slip == 0 && latest().gain == 1 && !latest().wet, "a car on the road");
        require(lambo::sound::replaces(66) && lambo::sound::replaces(69) && !lambo::sound::replaces(65) && !lambo::sound::replaces(74), "only the skids on asphalt are replaced");
        cars[0]->wheel[1].surface = 3;
        cars[0]->wheel[2].slip = 0.8f;
        wet = true;
        half(kEffects) = 50;
        level(Volume::Environment, 0.5);
        half(LAMBO_RACER_FIELD(1, in_tunnel)) = 1;
        lambo::sound::tick(rdram);
        require(latest().cars[0].kerb && latest().cars[0].asphalt == 0.75f && latest().cars[0].slip == 0.8f && latest().cars[0].tunnel && latest().wet &&
                std::abs(latest().gain - 0.25f) < 1e-6f, "kerb, slip, tunnel, water and volume");
        cars[0].reset();
        lambo::sound::tick(rdram);
        require(latest().cars[0].speed == 0 && latest().cars[0].tunnel, "a car without a fresh sample is silent");
        cars[0] = car;
        half(kPause) = 1;
        lambo::sound::tick(rdram);
        require(latest().count == 0, "the pause menu is silent");
        half(kPause) = 0;
        half(LAMBO_GUEST_GAME_STATE_ADDR) = 6;
        lambo::sound::tick(rdram);
        require(latest().count == 0, "so are the menus");
        half(LAMBO_GUEST_GAME_STATE_ADDR) = 8;
    }
    { // The echo needs no surroundings, and the main volume scales everything.
        choose(Choice::EnvironmentSounds, 0);
        level(Volume::Main, 0.5);
        lambo::sound::tick(rdram);
        require(latest().count == 1 && latest().gain == 0 && latest().cars[0].tunnel, "an echo alone");
        std::vector<std::int16_t> pcm(4096, 10000);
        lambo::sound::finish(pcm.data(), 2048, 48000);
        lambo::sound::finish(pcm.data(), 1, 48000);
        require(std::abs(pcm.back() - 5000) <= 1 && pcm[2] > 9900, "the main volume moves without a click");
        level(Volume::Main, 1);
        lambo::sound::tick(rdram);
        lambo::sound::finish(pcm.data(), 2048, 48000);
    }

    // The music. Answers with the volume that the cartridge's song must use.
    recomp_context context{};
    recomp_context* ctx = &context;
    enum { START, VOLUME, STOP };
    const auto ask = [&](int request, int volume) {
        ctx->r4 = request;
        ctx->r5 = volume;
        ctx->r2 = 99;
        const auto before = memory;
        lambo_music(rdram, ctx);
        require(memory == before, "the host writes no guest memory");
        return int(ctx->r2);
    };
    const auto refresh = [&] { lambo_music_refresh(rdram, ctx); return int(ctx->r2); };
    const auto heard = [&] {
        std::vector<std::int16_t> pcm(2 * 512);
        int peak = 0;
        for (int i = 0; i < 60; ++i) {
            std::fill(pcm.begin(), pcm.end(), std::int16_t(0));
            lambo::sound::finish(pcm.data(), 512, 48000);
            if (i > 50) peak = std::max(peak, std::abs(int(pcm[5])));
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        return peak;
    };
    half(kSong) = 4;
    half(kCircuit) = 2;
    require(refresh() == -1, "nothing to say without a song");
    require(ask(START, 20000) == 20000 && ask(VOLUME, 12000) == 12000 && refresh() == -1, "without files the game's song plays");
    level(Volume::Music, 0.5);
    require(refresh() == 6000 && refresh() == -1 && ask(VOLUME, 20000) == 10000, "the slider scales the game's song");
    require(ask(STOP, 0) == 0 && refresh() == -1 && heard() == 0, "stopped");

    { // A constant tone in WAV: the volume of the song scales it.
        std::vector<unsigned char> wav;
        const auto put = [&](std::uint32_t value, int bytes) { for (int i = 0; i < bytes; ++i) wav.push_back((unsigned char)(value >> (8 * i))); };
        const auto text = [&](const char* t) { wav.insert(wav.end(), t, t + 4); };
        text("RIFF"); put(36 + 48000 * 4, 4); text("WAVE"); text("fmt "); put(16, 4); put(1, 2); put(2, 2); put(48000, 4); put(48000 * 4, 4); put(4, 2); put(16, 2);
        text("data"); put(48000 * 4, 4);
        for (int i = 0; i < 96000; ++i) put(16000, 2);
        std::ofstream(folder / "music" / "circuit-3.wav", std::ios::binary).write(reinterpret_cast<const char*>(wav.data()), std::streamsize(wav.size()));
    }
    require(ask(START, 32767) == 0, "a file for the circuit silences the cartridge's song");
    require(std::abs(heard() - 8000) < 200, "and plays at the slider's level");
    require(ask(VOLUME, 16384) == 0 && std::abs(heard() - 4000) < 200, "a fade of the game fades it");
    level(Volume::Music, 1);
    require(refresh() == -1 && std::abs(heard() - 8000) < 200, "the slider applies live");
    choose(Choice::CustomMusic, 1);
    require(refresh() == 16384 && refresh() == -1, "turned off in a race, the game's song comes back");
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    require(heard() == 0 || heard() == 0, "and the file fades out");
    choose(Choice::CustomMusic, 0);
    require(refresh() == 0, "turned on again");
    ask(STOP, 0);
    half(kSong) = 1;
    require(ask(START, 32767) == 32767, "no file for the results: the game's song");
    std::ofstream(folder / "music" / "results.ogg") << "damaged";
    ask(STOP, 0);
    require(ask(START, 32767) == 32767, "a damaged file: the game's song");
    ask(STOP, 0);
    // The player holds the file until its fade-out has been heard.
    heard();
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    std::puts("PASS sound runtime");
}
