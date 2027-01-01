// The player's camera: stick to angles, the view cycle, and the race gate that
// decides whether a controller event belongs to the camera or to the menu.
#include "lambo_camera_control.h"
#include "viewer_off.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "lambo_config.h"
#include "lambo_log.h"
#include "lambo_physics.h"
#include "lambo_race_field.h"
#include "../guest/camera_orbit.h"

using namespace lambo::camera;
extern "C" void lambo_camera_control_tick(uint8_t*);
extern "C" int lambo_camera_control_view(uint8_t*, int, int);
extern "C" float lambo_camera_control_orbit(uint8_t*, int, int);

namespace {
double dynamic_fov = 0.0, shake_strength = 0.0;
bool chase_dynamics = false, extra_views = false;
std::optional<LamboVehicleTelemetry> sample; // of player 1
}
namespace lambo::config {
double camera_dynamic_fov() { return dynamic_fov; }
bool camera_chase_dynamics() { return chase_dynamics; }
double camera_shake_strength() { return shake_strength; }
bool camera_extra_views() { return extra_views; }
}
namespace lambo::physics {
std::optional<LamboVehicleTelemetry> latest_sample(int player) { return player == 1 ? sample : std::nullopt; }
}
volatile int g_log_threshold = -1;
extern "C" void lambo_log_write(LamboLogLevel, const char*, const char*, ...) {}
extern "C" float lambo_camera_speed_fov(int view);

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
    for (int i = 0; i < 4; ++i) {
        const float before = orbit.pitch();
        orbit.step({}, settings, true);
        require(before - orbit.pitch() < 20.0f, "the cockpit limit is reached without a cut");
    }
    require(orbit.pitch() == 30.0f, "the cockpit has its own limit");
    Orbit driver;
    for (int i = 0; i < 60; ++i) driver.step({0.0f, -1.0f}, settings, true);
    require(driver.pitch() == -4.0f, "looking up stops at the end of the sky");
    // It waits, then goes back all the way without a cut.
    const float left = orbit.yaw();
    for (int i = 0; i < 20; ++i) orbit.step({}, settings, false);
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

// A thumb that rests on the stick is not a push, in any direction.
void test_deadzone() {
    const Settings settings;
    for (float angle = 0; angle < 6.28f; angle += 0.4f) {
        Orbit orbit;
        const Stick rest{0.24f * std::cos(angle), 0.24f * std::sin(angle)};
        for (int i = 0; i < 3000; ++i) orbit.step(rest, settings, false);
        require(orbit.yaw() == 0.0f && orbit.pitch() == 0.0f, "a resting thumb never moves the camera");
        for (int i = 0; i < 10; ++i) orbit.step({1.0f, 0.5f}, settings, false);
        require(orbit.yaw() != 0.0f && orbit.pitch() != 0.0f, "a push does");
        for (int i = 0; i < 200; ++i) orbit.step(rest, settings, false);
        require(orbit.yaw() == 0.0f && orbit.pitch() == 0.0f, "a resting thumb does not hold back the return");
    }
    Orbit edge, full, open;
    edge.step({0.27f, 0.0f}, settings, false);
    require(edge.yaw() > 0.0f && edge.yaw() < 0.05f, "the camera starts slowly past the deadzone");
    full.step({1.0f, 0.0f}, settings, false);
    require(std::abs(full.yaw() - 170.0f / 30.0f) < 0.001f, "full stick keeps its speed");
    Settings none;
    none.deadzone = 0.0f;
    open.step({0.1f, 0.0f}, none, false);
    require(open.yaw() > 0.0f, "zero turns the deadzone off");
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

    // A press in the pit view, while paused or after the finish is not kept for later.
    require(yaw() != 0.0f, "the camera is turned before the pit");
    half(LAMBO_RACER_FIELD(1, pit_view), 1);
    request_view(0);
    ticks(10);
    require(view_active(0) && view(1) == 1, "the pit view drops the request");
    require(yaw() == 0.0f && !stick_active(0) && stick_active(1), "the pit view does not collect a turn");
    half(LAMBO_RACER_FIELD(1, pit_view), 0);
    publish_stick(0, {});
    ticks(1);
    require(yaw() == 0.0f && stick_active(0), "the race view starts afresh after the pit");
    request_view(0);
    half(0x800CE808, 1);
    ticks(1);
    half(0x800CE808, 0);
    ticks(1);
    require(view(1) == 1, "pausing drops the request");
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
    race();
    ticks(1);
    request_view(0);
    require(lambo_camera_control_view(nullptr, 1, 1) == 1, "without guest memory the guest's view stands");
    require(view(1) == 2, "and the request waits");
}

// "Until you change the view" covers the game's own buttons too.
void test_game_view_buttons() {
    half(0x800CE6AC, 6);
    ticks(1);
    race(2);
    Settings settings;
    settings.recentre = false;
    publish_settings(settings);
    require(view(1) == 1 && view(1, 2) == 1, "the race starts in the close view");
    publish_stick(0, {1.0f, 0.0f});
    publish_stick(1, {1.0f, 0.0f});
    ticks(10);
    publish_stick(0, {});
    publish_stick(1, {});
    ticks(1);
    const float held = yaw(1);
    for (int i = 0; i < 100; ++i) { ticks(1); view(1); view(1, 2); }
    require(held != 0.0f && yaw(1) == held && yaw(2) == held, "the camera stays where it was left");
    for (int i = 0; i < 100; ++i) { ticks(1); view(2); view(1, 2); }
    require(yaw(1) == 0.0f, "the game's own view button brings it back");
    require(yaw(2) == held, "for that player only");

    // Three presses are a whole cycle with three players, but still a view change.
    half(0x800CE6A4, 3);
    ticks(1);
    require(view(2, 2) == 2, "far view");
    for (int i = 0; i < 4; ++i) request_view(1);
    require(view(2, 2) == 2, "four presses are one step with three players");
    ticks(1);
    require(zoom(2) > 0.0f, "to the wide view");
    publish_settings({});
}

// Cockpit limits follow the view, without reading the guest's distance.
void test_cockpit_limit() {
    half(0x800CE6AC, 6);
    ticks(1);
    race();
    view(0);
    publish_stick(0, {0.0f, -1.0f});
    ticks(60);
    require(pitch() == -4.0f, "in the car, up stops at the sky's edge");
    publish_stick(0, {});
}

float part(int which, int channel = 1) { return lambo_camera_control_orbit(ram.data(), channel, which); }

// The hood and bumper come after the wide view, and only with the setting on.
void test_extra_views() {
    View current{1, false};
    const View full[] = {{2, false}, {3, false}, {2, true}, {0, false, kHoodMount}, {0, false, kBumperMount}, {0, false}, {1, false}};
    for (const View& expected : full) require((current = next_view(current, 1, true)) == expected, "the longer view order");
    require(next_view({0, false, kHoodMount}, 1, false) == View{0, false}, "a hood view ends with the setting");

    half(0x800CE6AC, 6);
    ticks(1);
    race();
    extra_views = true;
    require(view(3) == 3, "high view");
    request_view(0);
    request_view(0);
    require(view(3) == 0 && part(CAMERA_MOUNT) == CAMERA_MOUNT_HOOD, "two presses reach the hood");
    ticks(5);
    require(view(0) == 0 && part(CAMERA_MOUNT) == CAMERA_MOUNT_HOOD, "it lasts");
    request_view(0);
    require(view(0) == 0 && part(CAMERA_MOUNT) == CAMERA_MOUNT_BUMPER, "then the bumper");
    require(view(1) == 1 && part(CAMERA_MOUNT) == CAMERA_MOUNT_DRIVER, "the game's own buttons leave it");
    for (int i = 0; i < 7 * 3; ++i) request_view(0);
    require(view(1) == 1, "seven presses are a whole cycle");
    for (int i = 0; i < 4; ++i) request_view(0);
    require(view(1) == 0 && part(CAMERA_MOUNT) == CAMERA_MOUNT_HOOD, "back to the hood");
    extra_views = false;
    ticks(1);
    require(view(0) == 0 && part(CAMERA_MOUNT) == CAMERA_MOUNT_DRIVER, "turning the setting off goes back into the car");
}

// The movement with the car starts and stops with the race.
void test_movement() {
    half(0x800CE6AC, 6);
    ticks(1);
    race(2);
    view(1);
    LamboVehicleTelemetry car{};
    car.gear = 1;
    const auto drive = [&](int updates) {
        for (int i = 0; i < updates; ++i) {
            ++car.update;
            car.forward_speed = static_cast<float>(car.speed = car.speed < 300 ? car.speed + 3 : 300);
            car.side_speed = 20.0f;
            for (auto& wheel : car.wheel) { wheel.grounded = 1; wheel.surface = 2; }
            sample = car;
            ticks(1);
        }
    };
    drive(60);
    require(lambo_camera_speed_fov(1) == 0.0f && zoom() == 0.0f && part(CAMERA_SWAY) == 0.0f && part(CAMERA_SHAKE_Y) == 0.0f,
            "with the settings off a drive leaves the original camera exactly");
    dynamic_fov = 12.0;
    chase_dynamics = true;
    shake_strength = 1.0;
    car.speed = 0;
    drive(80);
    require(lambo_camera_speed_fov(1) > 3.0f && zoom() > 0.0f && part(CAMERA_SWAY) < 0.0f && part(CAMERA_SHAKE_X) != 0.0f,
            "with them on it moves the camera");
    require(lambo_camera_speed_fov(2) == 0.0f && zoom(2) == 0.0f, "only that player's");
    require(lambo_camera_speed_fov(0) == 0.0f && lambo_camera_speed_fov(5) == 0.0f, "a shared or unknown view stays");
    const float pull = zoom(), fov = lambo_camera_speed_fov(1);
    half(0x800CE808, 1);
    ticks(10);
    require(zoom() == pull && lambo_camera_speed_fov(1) == fov, "pause holds the picture");
    half(0x800CE808, 0);
    half(LAMBO_RACER_FIELD(1, pit_view), 1);
    ticks(1);
    require(zoom() == 0.0f && lambo_camera_speed_fov(1) == 0.0f, "the pit keeps its own framing");
    half(LAMBO_RACER_FIELD(1, pit_view), 0);
    for (const auto& scene : {std::array{8, 3, 4}, std::array{8, 1, 0}, std::array{6, -1, 0}}) {
        race();
        car.speed = 0;
        drive(80);
        require(lambo_camera_speed_fov(1) > 0.0f, "racing again");
        half(0x800CE6AC, scene[0]);
        half(0x800CE6B0, scene[1]);
        half(0x800CE6B4, scene[2]);
        ticks(1);
        require(lambo_camera_speed_fov(1) == 0.0f && zoom() == 0.0f, "the demo, the intro and the menus keep theirs");
    }
    dynamic_fov = shake_strength = 0.0;
    chase_dynamics = false;
    sample.reset();
}

void test_parse() {
    const auto angles = parse_orbit("-30:12.5");
    require(angles && angles->yaw == -30.0f && angles->pitch == 12.5f, "a fixed orbit");
    require(parse_orbit("270:90")->yaw == -90.0f && parse_orbit("270:90")->pitch == 60.0f, "its range");
    for (const char* bad : {"", "10", "10:", "10:5x", "10:5 ", "nan:0", "0:inf"})
        require(!parse_orbit(bad), "a malformed orbit is ignored");
    require(!parse_orbit(nullptr) && !parse_view(nullptr), "no override");
    require(*parse_view("0") == View{0, false} && *parse_view("3") == View{3, false} && *parse_view("4") == View{2, true},
            "a fixed view");
    require(*parse_view("5") == View{0, false, kHoodMount} && *parse_view("6") == View{0, false, kBumperMount}, "the low views");
    for (const char* bad : {"", "7", "-1", "1x", "wide"}) require(!parse_view(bad), "a malformed view is ignored");
}

// Run with LAMBO_CAMERA_ORBIT=30:10 and LAMBO_CAMERA_VIEW=4.
void test_overrides() {
    race();
    request_view(0);
    ticks(1);
    require(view(1) == 2 && yaw() == 30.0f && pitch() == 10.0f, "the capture aids fix the camera");
    ticks(30);
    require(view(2) == 2 && zoom() == kWideZoom && yaw() == 30.0f, "for the whole run");
}
} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--overrides") {
        test_overrides();
        return 0;
    }
    test_cycle();
    test_orbit();
    test_deadzone();
    test_race();
    test_game_view_buttons();
    test_cockpit_limit();
    test_extra_views();
    test_movement();
    test_parse();
}
