// The player's camera: stick to angles, the view cycle, and the race gate that
// decides whether a controller event belongs to the camera or to the menu.
#include "lambo_camera_control.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <vector>

#include "lambo_race_field.h"
#include "../guest/camera_orbit.h"

using namespace lambo::camera;
extern "C" void lambo_camera_control_tick(uint8_t*);
extern "C" int lambo_camera_control_view(uint8_t*, int, int);
extern "C" float lambo_camera_control_orbit(uint8_t*, int, int);

namespace {
void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
}

std::vector<uint8_t> ram(0x924000);
void half(uint32_t address, int value) {
    const auto stored = static_cast<int16_t>(value);
    std::memcpy(ram.data() + ((address - 0x80000000u) ^ 2), &stored, sizeof(stored));
}
void race(int players = 1) {
    half(0x800CE6AC, 8);
    half(0x800CE6B0, 3);
    half(0x800CE6B4, 0);
    half(0x800CE6A4, players);
    half(0x800CE808, 0);
    for (int channel = 1; channel <= 4; ++channel) {
        half(LAMBO_RACER_FIELD(channel, status), 0);
        half(LAMBO_RACER_FIELD(channel, pit_view), 0);
        half(0x80900100u + channel * 2, 900);
    }
}
void ticks(int count) { while (count-- > 0) lambo_camera_control_tick(ram.data()); }
float yaw(int channel = 1) { return lambo_camera_control_orbit(ram.data(), channel, CAMERA_ORBIT_YAW); }
float pitch(int channel = 1) { return lambo_camera_control_orbit(ram.data(), channel, CAMERA_ORBIT_PITCH); }
float zoom(int channel = 1) { return lambo_camera_control_orbit(ram.data(), channel, CAMERA_ORBIT_ZOOM); }
int view(int authored, int channel = 1) { return lambo_camera_control_view(ram.data(), channel, authored); }

void test_cycle() {
    View current{1, false};
    const View full[] = {{2, false}, {3, false}, {2, true}, {0, false}, {1, false}};
    for (const View& expected : full) require((current = next_view(current, 1)) == expected, "one player view order");
    current = {2, false};
    const View split[] = {{2, true}, {0, false}, {2, false}};
    for (const View& expected : split) require((current = next_view(current, 3)) == expected, "split screen view order");
}

void test_orbit() {
    Settings settings;
    Orbit orbit;
    orbit.step({}, settings, false);
    require(orbit.yaw() == 0.0f && orbit.pitch() == 0.0f, "an idle stick leaves the original view exactly");
    float last = 0;
    for (int i = 0; i < 400; ++i) {
        orbit.step({1.0f, 1.0f}, settings, false);
        require(std::abs(std::remainder(orbit.yaw() - last, 360.0f)) < 20.0f, "a turn stays below the camera cut limit");
        require(std::abs(orbit.yaw()) <= 180.0f && orbit.pitch() <= 60.0f, "angles stay in range");
        last = orbit.yaw();
    }
    require(orbit.pitch() == 60.0f, "the camera stops above the car");
    orbit.step({}, settings, true);
    require(orbit.pitch() == 30.0f, "the cockpit has its own limit");
    Orbit driver;
    for (int i = 0; i < 60; ++i) driver.step({0.0f, -1.0f}, settings, true);
    require(driver.pitch() == -4.0f, "looking up stops at the end of the sky");
    // It waits, then goes back all the way without a cut.
    const float left = orbit.yaw();
    for (int i = 0; i < 25; ++i) orbit.step({}, settings, false);
    require(orbit.yaw() == left, "the camera waits before it returns");
    for (int i = 0; i < 150; ++i) {
        const float before = orbit.yaw();
        orbit.step({}, settings, false);
        require(std::abs(before - orbit.yaw()) < 20.0f, "the return stays below the camera cut limit");
    }
    require(orbit.yaw() == 0.0f && orbit.pitch() == 0.0f, "the return ends exactly at zero");

    settings.recentre = false;
    for (int i = 0; i < 10; ++i) orbit.step({0.5f, 0.0f}, settings, false);
    const float held = orbit.yaw();
    for (int i = 0; i < 300; ++i) orbit.step({}, settings, false);
    require(held != 0.0f && orbit.yaw() == held, "without the return the camera stays");
    orbit.recentre();
    for (int i = 0; i < 300; ++i) orbit.step({}, settings, false);
    require(orbit.yaw() == 0.0f, "a view change still brings it back");

    Orbit plain, inverted;
    plain.step({0.7f, 0.7f}, settings, false);
    settings.invert_x = settings.invert_y = true;
    inverted.step({0.7f, 0.7f}, settings, false);
    require(plain.yaw() == -inverted.yaw() && plain.pitch() == -inverted.pitch() && plain.pitch() > 0.0f,
            "invert reverses both directions");
    settings.stick = false;
    Orbit off;
    off.step({1.0f, 1.0f}, settings, false);
    require(off.yaw() == 0.0f, "the setting turns the stick off");
    off.step({NAN, NAN}, Settings{}, false);
    require(off.yaw() == 0.0f && off.pitch() == 0.0f, "a broken sample does nothing");
}

void test_race() {
    publish_settings({});
    race(2);
    publish_stick(0, {1.0f, 0.0f});
    ticks(5);
    require(yaw(1) != 0.0f && yaw(2) == 0.0f, "each player turns their own camera");
    require(stick_active(0) && stick_active(1) && !stick_active(2) && view_active(0), "the race players are active");

    const float before = yaw();
    half(0x800CE808, 1);
    ticks(5);
    require(yaw() == before && !stick_active(0) && !view_active(0),
            "pause holds the picture and gives Select back to the menu");
    half(0x800CE808, 0);

    request_view(0);
    require(view(1) == 2 && view(2) == 2, "one press is one step");
    require(view(1, 2) == 1, "the other player keeps the view");
    request_view(0);
    require(view(2) == 3, "third view");
    request_view(0);
    require(view(3) == 2 && zoom() == 0.0f, "the wide view starts from the far one");
    ticks(30);
    require(zoom() == kWideZoom, "and moves out");
    require(view(2) == 2, "it lasts");
    require(view(1) == 1, "the game's own buttons leave it");
    ticks(30);
    require(zoom() == 0.0f, "and it moves back in");

    // A press in the pit view or after the finish is not kept for later.
    half(LAMBO_RACER_FIELD(1, pit_view), 1);
    request_view(0);
    ticks(1);
    require(view_active(0) && view(1) == 1, "the pit view drops the request");
    half(LAMBO_RACER_FIELD(1, pit_view), 0);
    half(LAMBO_RACER_FIELD(1, status), 1);
    request_view(0);
    ticks(1);
    require(!view_active(0) && stick_active(0) && view(1) == 1, "a finished car keeps only the stick");

    const int idle[][3] = {{8, 3, 4}, {8, 1, 0}, {8, 4, 0}, {8, 0, 0}, {6, -1, 0}};
    for (const auto& scene : idle) {
        race();
        publish_stick(0, {1.0f, 1.0f});
        ticks(3);
        require(yaw() != 0.0f, "racing again");
        half(0x800CE6AC, scene[0]);
        half(0x800CE6B0, scene[1]);
        half(0x800CE6B4, scene[2]);
        request_view(0);
        ticks(1);
        require(yaw() == 0.0f && pitch() == 0.0f && zoom() == 0.0f && !stick_active(0) && !view_active(0) &&
                view(1) == 1, "scenes outside a player's race keep the original camera");
    }
    require(view(7) == 7 && view(1, 0) == 1 && yaw(0) == 0.0f && yaw(5) == 0.0f, "bad channels and views pass through");
    lambo_camera_control_tick(nullptr);
}
} // namespace

int main() {
    test_cycle();
    test_orbit();
    test_race();
}
