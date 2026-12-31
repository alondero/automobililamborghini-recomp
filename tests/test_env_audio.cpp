// The sounds around the car, rendered offline and measured (docs/environment-audio.md).
#include "lambo_env_audio.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <vector>

using namespace lambo::env_audio;

static std::size_t allocations = 0;
__attribute__((noinline)) void* operator new(std::size_t size) {
    ++allocations;
    if (void* memory = std::malloc(size ? size : 1)) return memory;
    throw std::bad_alloc();
}
__attribute__((noinline)) void operator delete(void* memory) noexcept { std::free(memory); }
__attribute__((noinline)) void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }

namespace {
constexpr std::uint32_t kRate = 48000;
constexpr double kPi = 3.14159265358979;
[[noreturn]] void fail(const std::string& what) { std::fprintf(stderr, "FAIL %s\n", what.c_str()); std::exit(1); }
void require(bool condition, const std::string& what) { if (!condition) fail(what); }

using Pcm = std::vector<std::int16_t>;
Pcm render(Synth& synth, const Scene& scene, double seconds, std::uint32_t rate = kRate, const Pcm* echoed = nullptr, std::size_t chunk = 800) {
    const auto frames = std::size_t(seconds * rate);
    Pcm out(frames * 2);
    for (std::size_t at = 0; at < frames; at += chunk)
        synth.mix(out.data() + 2 * at, echoed ? echoed->data() + 2 * at : nullptr, std::min(chunk, frames - at), rate, scene);
    return out;
}
double rms(const Pcm& pcm, double from = 0, double to = 1e9, std::uint32_t rate = kRate) {
    double sum = 0;
    std::size_t count = 0;
    for (std::size_t i = std::size_t(from * rate) * 2; i < std::min(pcm.size(), std::size_t(std::min(to, 1e6) * rate) * 2); ++i, ++count)
        sum += double(pcm[i]) * pcm[i];
    return count ? std::sqrt(sum / double(count)) : 0;
}
// Power near one frequency, over windows of 2048 samples.
double band(const Pcm& pcm, double low, double high) {
    double total = 0;
    const std::size_t size = 2048;
    for (double hertz = low; hertz <= high; hertz *= 1.06) {
        const double w = 2 * kPi * hertz / kRate;
        for (std::size_t start = kRate; start + size <= pcm.size() / 2; start += size * 2) {
            double re = 0, im = 0;
            for (std::size_t i = 0; i < size; ++i) {
                const double x = pcm[2 * (start + i)] * (0.5 - 0.5 * std::cos(2 * kPi * double(i) / size));
                re += x * std::cos(w * double(i)); im += x * std::sin(w * double(i));
            }
            total += re * re + im * im;
        }
    }
    return total;
}
Scene driving(float speed, float slip = 0) {
    Scene scene;
    scene.count = 1;
    scene.gain = 1;
    scene.cars[0].speed = speed;
    scene.cars[0].slip = slip;
    return scene;
}
Pcm steady(const Scene& scene, double seconds = 2.5) { Synth synth; return render(synth, scene, seconds); }
double level(const Scene& scene) { return rms(steady(scene), 1); }
}

int main() {
    { // Silence: nothing is added in the menus, for a parked car or with the effects off.
        Pcm quiet{100, -100, 32767, -32768}, before = quiet;
        Synth synth;
        synth.mix(quiet.data(), nullptr, 2, kRate, {});
        require(quiet == before, "no cars change nothing");
        require(level(driving(0)) == 0, "a parked car makes no sound");
        Scene off = driving(250, 1);
        off.gain = 0;
        require(level(off) == 0, "effects volume 0 is silent");
        synth.mix(nullptr, nullptr, 100, kRate, driving(200));
        synth.mix(quiet.data(), nullptr, 2, 0, driving(200));
        require(quiet == before, "a bad buffer or rate is refused");
    }
    { // Louder with speed, and the wind adds most above 140 km/h.
        double last = 0;
        std::vector<double> levels;
        for (float speed : {20.f, 60.f, 100.f, 140.f, 180.f, 220.f, 260.f, 300.f}) {
            levels.push_back(level(driving(speed)));
            require(levels.back() > last, "louder at " + std::to_string(speed));
            last = levels.back(); std::printf("%3.0f km/h: %.0f\n", speed, last);
        }
        const auto wind = [](float speed) { return band(steady(driving(speed)), 500, 2500); };
        require(wind(260) > 25 * wind(120), "wind takes over at speed");
        require(levels.back() > 600 && levels.back() < 1300, "the surroundings stay under the engine");
    }
    { // Tires: louder with slip, and a squeal has its own note.
        double last = level(driving(120));
        for (float slip : {0.3f, 0.5f, 0.7f, 0.85f, 1.0f}) {
            const double now = level(driving(120, slip));
            std::printf("slip %.2f: %.0f\n", slip, now);
            require(now > last, "louder at slip " + std::to_string(slip));
            last = now;
        }
        const Pcm squeal = steady(driving(120, 1));
        require(band(squeal, 800, 1000) > 8 * band(squeal, 3000, 3750), "a squeal is a note");
        require(level(driving(3, 1)) < 0.2 * level(driving(120, 1)), "no squeal at walking pace");
        Scene wet = driving(120, 1);
        wet.wet = true;
        require(band(steady(wet), 800, 1000) < 0.3 * band(squeal, 800, 1000), "a wet road does not squeal");
        Scene grass = driving(120, 1);
        grass.cars[0].asphalt = 0;
        require(band(steady(grass), 800, 1000) < 0.3 * band(squeal, 800, 1000), "nor does grass");
        Scene air = driving(120, 1);
        air.cars[0].ground = 0;
        require(level(air) < 0.4 * level(driving(120, 1)), "a car in the air has no road under it");
    }
    { // Water hisses; ribs beat at the speed of the car.
        Scene wet = driving(180);
        wet.wet = true;
        require(band(steady(wet), 5000, 9000) > 4 * band(steady(driving(180)), 5000, 9000), "water hisses");
        Scene kerb = driving(81); // 22.5 metres a second over ribs 0.45 m apart: 50 Hz
        const double without = band(steady(kerb), 95, 105);
        kerb.cars[0].kerb = true;
        const Pcm ribs = steady(kerb);
        require(band(ribs, 97, 103) > 6 * without, "a kerb rumbles");
        require(band(ribs, 97, 103) > 2 * band(ribs, 118, 126), "at the beat of its ribs");
    }
    { // A tunnel echoes: one click rings on, falls by 60 dB in one to three seconds, and only inside.
        Pcm click(std::size_t(6 * kRate) * 2);
        for (std::size_t i = 0; i < 96; ++i) click[std::size_t(kRate) * 2 + i] = 20000;
        Scene inside;
        inside.count = 1;
        inside.gain = 1;
        inside.cars[0].tunnel = true;
        Synth in, out;
        const Pcm wet = render(in, inside, 6, kRate, &click);
        require(in.tunnel() > 0.99f, "inside");
        Scene open = inside;
        open.cars[0].tunnel = false;
        require(rms(render(out, open, 3, kRate, &click)) == 0 && out.tunnel() == 0, "no echo in the open");
        inside.reverb = false;
        Synth off;
        require(rms(render(off, inside, 3, kRate, &click)) == 0, "the echo has a switch");
        const double early = rms(wet, 1.10, 1.20), later = rms(wet, 1.60, 1.70);
        require(early > 40 && later > 0 && later < early, "the click rings on");
        const double seconds = 0.5 * 60 / (20 * std::log10(early / later));
        std::printf("tunnel: 60 dB in %.2f s\n", seconds);
        require(seconds > 1.0 && seconds < 3.0, "a tunnel's tail");
        // After the exit the tail dies and the wet share is 0 again.
        Synth leaving;
        inside.reverb = true;
        render(leaving, inside, 1);
        render(leaving, open, 3);
        require(leaving.tunnel() == 0, "the echo is gone after the exit");
    }
    { // Hard cases: no wrap-around, no bad numbers, no steps, no memory requests.
        Scene all = driving(400, 1);
        all.wet = true;
        all.count = 4;
        for (Car& car : all.cars) { car = all.cars[0]; car.kerb = car.tunnel = true; }
        Pcm loud(std::size_t(3 * kRate) * 2);
        for (std::size_t i = 0; i < loud.size(); ++i) loud[i] = 32767;
        const Pcm engines = loud;
        static Synth synth;
        allocations = 0;
        for (std::size_t at = 0; at < 3 * kRate; at += 800) synth.mix(loud.data() + 2 * at, engines.data() + 2 * at, 800, kRate, all);
        const bool none = allocations == 0;
        require(none, "mix() requests no memory");
        std::size_t low = 0;
        for (std::int16_t s : loud) low += s < 0;
        require(low < loud.size() / 50, "a loud mix is held at the top, never wrapped");
        Scene broken = driving(NAN, INFINITY);
        broken.cars[0].asphalt = broken.cars[0].ground = NAN;
        broken.gain = 1;
        static Synth second;
        Pcm bad = render(second, broken, 0.5);
        require(rms(render(second, driving(200), 2), 1) > 50, "bad numbers do not stay in the filters");
        broken.count = 99;
        render(second, broken, 0.1);
    }
    { // Buffer sizes cannot change the sound; neither can the rate change its level much.
        Synth a, b, c;
        require(render(a, driving(200, 0.8f), 1, kRate, nullptr, 800) == render(b, driving(200, 0.8f), 1, kRate, nullptr, 137), "chunks");
        const double slow = rms(render(c, driving(200, 0.5f), 2, 22050), 1, 2, 22050), fast = level(driving(200, 0.5f));
        require(slow > fast * 0.6 && slow < fast * 1.7, "levels hold at the game's own rate");
    }
    { // Changes are smooth: no step larger than the sound itself makes.
        Synth synth;
        render(synth, driving(250), 1);
        const Pcm stop = render(synth, driving(0), 1);
        require(rms(stop, 0, 0.02) > 3 * rms(stop, 0.4, 0.5), "a stop fades");
    }
    const auto begin = std::chrono::steady_clock::now();
    static Synth timed;
    Scene busy = driving(250, 0.8f);
    busy.count = 4;
    for (Car& car : busy.cars) car = busy.cars[0];
    Pcm buffer(800 * 2);
    for (int i = 0; i < 60; ++i) { std::fill(buffer.begin(), buffer.end(), std::int16_t(0)); timed.mix(buffer.data(), buffer.data(), 800, kRate, busy); }
    std::printf("four cars: one second of sound in %.1f ms\n",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count());
    publish(busy);
    require(latest().count == 4, "the scene is handed over");
    std::puts("PASS environment audio");
}
