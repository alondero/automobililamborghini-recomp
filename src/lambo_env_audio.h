// SPDX-License-Identifier: GPL-3.0-or-later
// The sounds around a car that the N64 game does not have: wind, the road and its
// kerbs, tires that lose their grip, water, and the echo of a tunnel. All of it is
// computed; the port ships no recording. See docs/environment-audio.md.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace lambo::env_audio {
constexpr std::size_t kCars = 4;

// One player's car as the game last updated it.
struct Car {
    float speed = 0;     // km/h, as on the speedometer
    float slip = 0;      // 0 to 1: how much of the tires' grip is gone
    float asphalt = 1;   // share of the wheels on asphalt
    float ground = 1;    // share of the wheels on the ground
    bool kerb = false;
    bool tunnel = false;
};
struct Scene {
    std::array<Car, kCars> cars{};
    int count = 0;       // 0 is silence, as in the menus
    bool wet = false;
    float gain = 0;      // 0 to 1, with the game's effects volume
    bool reverb = true;  // the tunnel echo
};

// Audio-thread DSP. mix() reads no game memory, takes no lock and allocates nothing.
class Synth {
public:
    // Adds the scene to `stereo`. `echoed` holds what also sounds back from a tunnel's walls,
    // such as the engines; it may be null.
    void mix(std::int16_t* stereo, const std::int16_t* echoed, std::size_t frames, std::uint32_t rate, const Scene& scene);
    float tunnel() const { return tunnel_; } // 0 in the open, 1 inside

private:
    struct Resonator {
        float b0 = 0, a1 = 0, a2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        void tune(float hertz, float sharpness, float rate);
        float run(float x);
    };
    struct Voice {
        float wind = 0, road = 0, kerb = 0, squeal = 0, scrub = 0, spray = 0, speed = 0; // smoothed levels
        float low = 0, low2 = 0, hiss = 0, wander = 0, gust = 0, gust_target = 0;
        double kerb_phase = 0, squeal_phase = 0;
        std::uint32_t noise = 0;
        Resonator breeze, whistle, squeal_a, squeal_b, scrub_band;
    };
    static constexpr std::size_t kLines = 8, kLongest = 8192, kEarly = 8192;
    float echo(float in, float& right);
    void prepare(std::uint32_t rate);

    std::array<Voice, kCars> voices_{};
    std::array<std::array<float, kLongest>, kLines> lines_{};
    std::array<float, kEarly> early_{};
    std::array<float, kLines> damped_{}, feedback_{};
    std::array<std::size_t, kLines> lengths_{};
    std::array<std::size_t, 6> taps_{};
    std::size_t at_ = 0;
    std::uint64_t clock_ = 0;
    std::uint32_t rate_ = 0;
    float tunnel_ = 0, damping_ = 0;
};

// Game thread: the scene of this frame. Audio thread: takes a whole one per buffer.
void publish(const Scene& scene);
Scene latest();

} // namespace lambo::env_audio
