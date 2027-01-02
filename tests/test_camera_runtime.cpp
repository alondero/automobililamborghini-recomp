#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <vector>

#include "lambo_camera_projection.h"
#include "viewer_off.h"
#include "lambo_log.h"

extern "C" unsigned int lambo_camera_scale_bits(unsigned int, uint8_t*);
extern "C" unsigned int lambo_camera_height_bits(unsigned int, uint8_t*);
extern "C" unsigned int lambo_camera_fov_bits(unsigned int, uint8_t*, int);
extern "C" float lambo_camera_sky_vertical_fov(uint8_t* rdram);
extern "C" unsigned long long lambo_camera_view_cone_cos_bits(uint8_t* rdram);

// Only configuration and logging are faked; exercise the production shims.
namespace lambo::config {
double camera_distance_scale() { return 2.0; }
double camera_height_scale() { return 0.5; }
double camera_fov_add() { return 20.0; }
}
static float speed_degrees[5] = {}; // by view
extern "C" float lambo_camera_speed_fov(int view) { return speed_degrees[view]; }
volatile int g_log_threshold = -1;
extern "C" void lambo_log_write(LamboLogLevel, const char*, const char*, ...) {}

namespace {
void expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}
unsigned int bits(float value) {
    unsigned int result;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}
}

int main() {
    std::vector<uint8_t> ram(8 * 1024 * 1024);
    auto half = [&](uint32_t address, int16_t value) {
        // Host RAM stores each big-endian guest halfword at byte offset XOR 2.
        std::memcpy(ram.data() + ((address & 0x7fffff) ^ 2), &value, sizeof(value));
    };
    auto check = [&](bool racing) {
        expect(lambo_camera_scale_bits(bits(900.0f), ram.data()) ==
                   bits(racing ? 1800.0f : 900.0f), "distance follows current sequence");
        expect(lambo_camera_height_bits(bits(300.0f), ram.data()) ==
                   bits(racing ? 150.0f : 300.0f), "height follows current sequence");
        for (float fov : {20.0f, 32.0f, 40.0f, 52.0f}) {
            expect(lambo_camera_fov_bits(bits(fov), ram.data(), 0) ==
                       bits(racing ? fov + 20.0f : fov), "FOV follows current sequence");
            expect(lambo_camera_sky_vertical_fov(ram.data()) == (racing ? fov + 20.0f : fov),
                   "sky FOV follows the current projection");
            expect((lambo_camera_view_cone_cos_bits(ram.data()) == 0x3FEC5A1CAC083127ull) == !racing,
                   "view cone resets bit-for-bit on leaving gameplay");
        }
    };
    // Player countdowns use the configured camera before GO, in every race
    // mode. The phase transition must also retain the projection companions
    // before another FOV hook runs, including a return to countdown on reload.
    for (int mode = 0; mode < 4; ++mode) {
        half(0x800CE6AC, 8);
        half(0x800CE6B0, 2);
        half(0x800CE6B4, mode);
        check(true);
        const auto cone = lambo_camera_view_cone_cos_bits(ram.data());
        const auto sky_fov = lambo_camera_sky_vertical_fov(ram.data());
        for (int phase : {3, 2}) {
            half(0x800CE6B0, phase);
            expect(lambo_camera_view_cone_cos_bits(ram.data()) == cone,
                   "countdown/GO transition retains view cone");
            expect(lambo_camera_sky_vertical_fov(ram.data()) == sky_fov,
                   "countdown/GO transition retains sky FOV");
            check(true);
        }
    }
    // Repeat without resetting host state or touching settings: title/demo,
    // countdown, racing, pause, results, and back to intro.
    for (int repeat = 0; repeat < 3; ++repeat) {
        for (int state = 0; state <= 8; ++state) {
            half(0x800CE6AC, state);
            for (int phase = 0; phase <= 5; ++phase) {
                half(0x800CE6B0, phase);
                for (int mode = 0; mode <= 4; ++mode) {
                    half(0x800CE6B4, mode);
                    check(state == 8 && (phase == 2 || phase == 3) && mode != 4);
                }
            }
        }
        half(0x800CE6AC, 8);
        half(0x800CE6B0, 3);
        half(0x800CE6B4, 0);
        half(0x800CE808, 1);
        check(true); // Pause retains race framing.
        half(0x800CE808, 0);
        half(0x800CE6AC, 0);
        check(false);
    }
    // Measured boot/title, attract, and race-exit tuples (camera-sequences.md),
    // plus results: read companions after an adjusted race with NO intervening
    // FOV hook. The initial test only exercised transitions that called FOV.
    constexpr int scripted[][3] = {
        {4, -1, 0}, {6, -1, 0}, {6, -1, 4}, {8, 1, 0},
        {8, 2, 4}, {8, 3, 4}, {8, 4, 0}, {8, 5, 0}
    };
    for (const auto& scene : scripted) {
        half(0x800CE6AC, 8);
        half(0x800CE6B0, 3);
        half(0x800CE6B4, 0);
        lambo_camera_fov_bits(bits(20.0f), ram.data(), 0);
        half(0x800CE6AC, scene[0]);
        half(0x800CE6B0, scene[1]);
        half(0x800CE6B4, scene[2]);
        expect(lambo_camera_view_cone_cos_bits(ram.data()) == 0x3FEC5A1CAC083127ull,
               "state exit must neutralize view cone without another FOV hook");
        expect(lambo_camera_sky_vertical_fov(ram.data()) == 20.0f,
               "state exit must use authored sky FOV without another FOV hook");
    }
    expect(lambo_camera_view_cone_cos_bits(nullptr) == 0x3FEC5A1CAC083127ull,
           "missing guest RAM neutralizes view-cone correction");
    expect(lambo_camera_sky_vertical_fov(nullptr) == 20.0f,
           "missing guest RAM preserves authored sky FOV");
    expect(lambo_camera_scale_bits(bits(900.0f), nullptr) == bits(900.0f),
           "missing guest RAM preserves distance");
    expect(lambo_camera_height_bits(bits(300.0f), nullptr) == bits(300.0f),
           "missing guest RAM preserves height");
    expect(lambo_camera_fov_bits(bits(40.0f), nullptr, 0) == bits(40.0f),
           "missing guest RAM preserves FOV");

    // The speed of each car widens its own view, its sky and its cone together. The
    // split layout's 20 degrees take half of what 40 degrees take.
    half(0x800CE6AC, 8);
    half(0x800CE6B0, 3);
    half(0x800CE6B4, 0);
    speed_degrees[1] = 10.0f;
    speed_degrees[2] = 0.0f;
    expect(lambo_camera_fov_bits(bits(40.0f), ram.data(), 1) == bits(70.0f), "speed adds to the view");
    expect(lambo_camera_fov_bits(bits(20.0f), ram.data(), 1) == bits(45.0f), "in proportion to it");
    expect(lambo_camera_fov_bits(bits(20.0f), ram.data(), 2) == bits(40.0f), "only for that player");
    double cones[3];
    for (int view : {1, 2}) {
        half(0x800CE6A6, view);
        const auto cone = lambo_camera_view_cone_cos_bits(ram.data());
        std::memcpy(&cones[view], &cone, sizeof(cone));
        const float fov = view == 1 ? 45.0f : 40.0f;
        expect(lambo_camera_sky_vertical_fov(ram.data()) == fov, "each view has its own sky");
        expect(cones[view] == lambo_view_cone_cos(kAuthoredViewConeCos, 20.0, fov), "each view has its own cone");
    }
    expect(cones[1] < cones[2], "the faster car sees the wider cone");
    expect(lambo_camera_fov_bits(bits(32.0f), ram.data(), 0) == bits(52.0f), "a shared projection ignores speed");
    half(0x800CE6A6, 1);
    expect(lambo_camera_sky_vertical_fov(ram.data()) == 52.0f, "and is every view's");
    half(0x800CE6A6, 0);
    std::cout << "camera runtime tests passed\n";
}
