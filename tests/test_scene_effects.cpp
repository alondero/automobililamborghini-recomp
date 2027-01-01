// Speed blur of the race picture: its curve, its easing, and which picture gets it.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <vector>

#include "lambo_physics.h"
#include "viewer_off.h"
#include "lambo_scene_effects.h"
#include "lambo_showroom.h"
#include "recomp.h"

static std::optional<LamboVehicleTelemetry> cars[4];
namespace lambo::physics {
std::optional<LamboVehicleTelemetry> latest_sample(int player) { return cars[player - 1]; }
}

// lambo_showroom.cpp and lambo_car_paint.cpp have their own tests.
static bool in_showroom = false;
namespace lambo::showroom {
bool draws(std::uint8_t*) { return in_showroom; }
float shown() { return 0.5f; }
std::shared_ptr<const lambo::paint::Scene> reflections() { return std::make_shared<lambo::paint::Scene>(); }
}
// Object 3 is a car with paint of its player's own.
lambo::paint_shop::Shine lambo::paint_shop::shine(std::uint8_t*, int object) {
    return object == 3 ? Shine{{0.5f, 0.25f, 0}, 0.4f} : Shine{};
}
static int captures = 0;
std::shared_ptr<const lambo::paint::Scene> lambo::paint::capture(std::uint8_t*) {
    ++captures;
    return std::make_shared<Scene>();
}

static void require(bool value, const char* message) {
    if (value) return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::exit(1);
}

static std::vector<uint8_t> memory(8 * 1024 * 1024);
static void write_half(uint32_t address, int value) {
    uint8_t* rdram = memory.data();
    MEM_H(0, static_cast<gpr>(static_cast<int32_t>(address))) = int16_t(value);
}

int main() {
    using namespace lambo::scene;
    float last = 0.0f;
    for (int speed = -50; speed <= 500; ++speed) {
        const float blur = speed_blur(float(speed));
        require(blur >= last && blur <= 1.0f, "the blur grows with speed and stays in range");
        if (speed <= 100) require(blur == 0.0f, "no blur at town speed");
        last = blur;
    }
    require(last == 1.0f, "full blur at top speed");
    require(speed_blur(std::numeric_limits<float>::quiet_NaN()) == 0.0f, "a bad speed gives no blur");

    constexpr uint32_t kRoots[] = {0x800BF400u, 0x800C6E50u};
    write_half(0x800CE6ACu, 8);
    write_half(0x800CE6A4u, 2);
    LamboVehicleTelemetry fast{}, slow{};
    fast.speed = 330;
    slow.speed = 50;
    Frame frame;
    for (unsigned update = 1; update <= 60; ++update) {
        fast.update = slow.update = update;
        cars[0] = fast;
        cars[1] = slow;
        cars[2] = fast; // Not in this two-player race.
        const float before = frame.blur[0];
        publish(memory.data(), kRoots[update & 1]);
        frame = take(kRoots[update & 1]);
        require(frame.race && frame.blur[0] >= before && frame.blur[0] - before <= 0.3f, "the blur rises without a jump");
    }
    require(frame.shine[3].flakes[0] == 0.5f && frame.shine[3].gloss == 0.4f && frame.shine[4].gloss == 1.0f, "a finish stays with its car");
    require(frame.blur[0] == 1.0f && frame.blur[1] == 0.0f && frame.blur[2] == 0.0f, "each view has its own car's blur");
    require(!take(kRoots[0]).race, "a frame is used once");

    // Paused: the cars make no new samples.
    for (int i = 0; i < 60; ++i) {
        publish(memory.data(), kRoots[0]);
        frame = take(kRoots[0]);
    }
    require(frame.race && frame.blur[0] == 0.0f, "a paused picture is sharp");

    fast.update = 1000;
    cars[0] = fast;
    publish(memory.data(), kRoots[0]);
    require(take(kRoots[0]).blur[0] > 0.0f, "driving on brings the blur back");
    write_half(0x800CE6ACu, 5);
    publish(memory.data(), kRoots[0]);
    frame = take(kRoots[0]);
    require(!frame.race && frame.blur[0] == 0.0f && !frame.paint, "menus have no effects");
    in_showroom = true;
    publish(memory.data(), kRoots[0]);
    frame = take(kRoots[0]);
    require(!frame.race && frame.showroom && frame.showroom_light == 0.5f && frame.paint && frame.blur[0] == 0.0f, "the showroom has its own light");
    in_showroom = false;
    require(captures > 0, "a race picture carries the light around the cars");
    publish(memory.data(), 0x80000000u);
    require(!take(0x80000000u).race, "an unknown task has no effects");
    std::puts("scene effects tests passed");
}
