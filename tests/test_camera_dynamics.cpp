// The camera's movement with the car: speed view, chase distance, lean and shake,
// over made-up drives. One step is one game update, 1/30 s.
#include "lambo_camera_dynamics.h"
#include "lambo_camera_projection.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

using namespace lambo::camera;

namespace {
void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
}

constexpr DynamicsSettings kAll{12.0f, true, 1.0f};

// Speeds in km/h; a world unit per update is taken as 1 km/h.
struct Drive {
    LamboVehicleTelemetry car{};
    Dynamics camera;
    DynamicsSettings settings = kAll;
    Drive() {
        for (auto& wheel : car.wheel) wheel.grounded = 1;
        car.gear = 1;
    }
    const Motion& update(float speed) {
        ++car.update;
        car.speed = static_cast<int32_t>(speed);
        car.forward_speed = speed;
        camera.step(&car, settings);
        const Motion& m = camera.motion();
        for (float value : {m.fov, m.pull, m.sway, m.roll, m.shake_x, m.shake_y})
            require(std::isfinite(value), "every part stays finite");
        require(m.fov >= 0.0f && m.fov <= settings.speed_fov, "the view stays inside its limit");
        require(m.pull >= kMinPull && m.pull <= kMaxPull, "the distance stays inside its limits");
        require(std::fabs(m.sway) <= kMaxSway && std::fabs(m.roll) <= kMaxRoll, "sway and lean stay inside their limits");
        require(std::fabs(m.shake_x) <= kMaxShake && std::fabs(m.shake_y) <= kMaxShake, "shake stays inside its limit");
        return m;
    }
};

bool still(const Motion& m) {
    return m.fov == 0.0f && m.pull == 0.0f && m.sway == 0.0f && m.roll == 0.0f && m.shake_x == 0.0f && m.shake_y == 0.0f;
}

void test_curve() {
    float last = 0.0f;
    for (float speed = 0.0f; speed <= 400.0f; speed += 0.5f) {
        const float degrees = speed_fov(speed, kMaxSpeedFov);
        require(degrees >= last && degrees <= kMaxSpeedFov, "the view never narrows as the speed rises");
        last = degrees;
    }
    require(speed_fov(kSpeedFovStart, 20.0f) == 0.0f && speed_fov(kSpeedFovEnd, 20.0f) == 20.0f, "the ends of the curve");
    require(std::fabs(speed_fov(200.0f, 20.0f) - 10.0f) < 0.001f, "half way at 200 km/h");
    require(speed_fov(300.0f, 0.0f) == 0.0f && speed_fov(300.0f, 500.0f) <= kMaxSpeedFov, "the maximum is limited");
    require(speed_fov(std::numeric_limits<float>::quiet_NaN(), 20.0f) == 0.0f, "a broken speed adds nothing");
}

void test_stationary() {
    Drive drive;
    for (int i = 0; i < 300; ++i) require(still(drive.update(0.0f)), "a parked car leaves the original camera exactly");
}

void test_pull_away() {
    Drive drive;
    float last = 0.0f, most = 0.0f;
    for (int i = 0; i <= 300; ++i) {
        const Motion& m = drive.update(static_cast<float>(i));
        require(m.fov >= last, "the view widens all the way to top speed");
        last = m.fov;
        most = std::max(most, m.pull);
    }
    require(last > 8.0f, "the view is wide at 300 km/h");
    require(most > 0.03f, "the camera falls back while the car accelerates");
    float pull = drive.camera.motion().pull;
    for (int i = 0; i < 300; ++i) {
        const float next = drive.update(300.0f).pull;
        require(next >= 0.0f && next <= pull + 1.0e-3f, "the distance recovers without swinging past");
        pull = next;
    }
    require(pull == 0.0f, "and ends exactly at the view's own distance");
}

void test_braking() {
    Drive drive;
    for (int i = 0; i < 300; ++i) drive.update(300.0f);
    float least = 0.0f;
    for (float speed = 300.0f; speed > 0.0f; speed -= 3.0f) least = std::min(least, drive.update(speed).pull);
    require(least < -0.02f, "the camera closes up under braking");
    for (int i = 0; i < 400; ++i) {
        const float pull = drive.update(0.0f).pull;
        require(pull <= 0.0f, "it returns without swinging past");
    }
    require(still(drive.camera.motion()), "a stop ends at the original camera exactly");
}

void test_shift() {
    Drive steady, shifting;
    for (int i = 0; i < 200; ++i) { steady.update(150.0f); shifting.update(150.0f); }
    shifting.car.gear = 2;
    float most = 0.0f;
    for (int i = 0; i < 60; ++i) {
        steady.update(150.0f);
        most = std::max(most, shifting.update(150.0f).pull - steady.camera.motion().pull);
    }
    require(most > 0.01f, "a gear change kicks the camera back");
    shifting.car.gear = 1;
    for (int i = 0; i < 30; ++i) shifting.update(150.0f);
    require(shifting.camera.motion().pull < 0.005f, "changing down does not");
}

void test_drift() {
    Drive left, right;
    for (int i = 0; i < 90; ++i) {
        left.car.side_speed = -30.0f;
        left.car.yaw_rate = 0.02f;
        right.car.side_speed = 30.0f;
        right.car.yaw_rate = -0.02f;
        left.update(150.0f);
        right.update(150.0f);
    }
    const Motion &a = left.camera.motion(), &b = right.camera.motion();
    require(a.sway > 10.0f && std::fabs(a.sway + b.sway) < 0.001f, "the camera trails a slide, the same on both sides");
    require(std::fabs(a.roll) > 1.0f && std::fabs(a.roll + b.roll) < 0.001f, "and leans, the same on both sides");
    left.car.side_speed = left.car.yaw_rate = 0.0f;
    for (int i = 0; i < 300; ++i) left.update(150.0f);
    require(left.camera.motion().sway == 0.0f && left.camera.motion().roll == 0.0f, "a straight road ends both exactly");
}

float shake(const Motion& m) { return std::max(std::fabs(m.shake_x), std::fabs(m.shake_y)); }

void test_shake() {
    Drive drive;
    for (int i = 0; i < 30; ++i) drive.update(200.0f);
    drive.car.wall_corners = 1;
    drive.car.wall_impact = 60.0f;
    float most = shake(drive.update(190.0f));
    drive.car.wall_corners = 0;
    drive.car.wall_impact = 0.0f;
    for (int i = 0; i < 15; ++i) most = std::max(most, shake(drive.update(190.0f)));
    require(most > kMaxShake * 0.3f, "a wall shakes the camera");
    require(shake(drive.camera.motion()) < 1.0e-4f, "the shake is over half a second later");

    // Kerbs shake for as long as the wheels are on them.
    drive.car.wheel[0].surface = drive.car.wheel[2].surface = 3;
    most = 0.0f;
    for (int i = 0; i < 90; ++i) most = std::max(most, shake(drive.update(190.0f)));
    require(most > 0.5f && most < kMaxShake * 0.5f, "a kerb is felt, less than a wall");
    drive.car.wheel[0].surface = drive.car.wheel[2].surface = 0;
    require(shake(drive.update(190.0f)) == 0.0f, "and stops with it");

    // A jump. One wheel or one update in the air is not one.
    const auto fly = [&](int updates) {
        for (auto& wheel : drive.car.wheel) wheel.grounded = 0;
        drive.car.vertical_speed = -30.0f;
        for (int i = 0; i < updates; ++i) require(shake(drive.update(190.0f)) == 0.0f, "the air is smooth");
        for (auto& wheel : drive.car.wheel) wheel.grounded = 1;
        drive.car.vertical_speed = 0.0f;
        return shake(drive.update(190.0f));
    };
    require(fly(1) == 0.0f, "a hop is not a landing");
    require(fly(20) > 0.0f, "a landing shakes the camera");
}

void test_off() {
    Drive drive;
    drive.settings = {};
    for (int i = 0; i < 400; ++i) {
        drive.car.side_speed = 40.0f;
        drive.car.yaw_rate = 0.03f;
        drive.car.gear = 1 + i / 80;
        drive.car.wall_corners = i % 50 == 0;
        drive.car.wall_impact = 60.0f;
        drive.car.wheel[1].surface = 2;
        require(still(drive.update(static_cast<float>(i))), "everything off is the original camera exactly");
    }
    // Turning it off while it moves.
    Drive live;
    for (int i = 0; i < 200; ++i) { live.car.side_speed = 30.0f; live.update(static_cast<float>(i)); }
    require(!still(live.camera.motion()), "it moves while on");
    live.settings = {};
    require(still(live.update(200.0f)), "turning it off takes effect at once");
}

void test_samples() {
    Dynamics camera;
    for (int i = 0; i < 100; ++i) camera.step(nullptr, kAll);
    require(still(camera.motion()), "no car, no movement");
    Drive broken;
    broken.car.side_speed = broken.car.yaw_rate = broken.car.wall_impact = std::numeric_limits<float>::infinity();
    broken.car.wall_corners = 1;
    broken.car.vertical_speed = std::numeric_limits<float>::quiet_NaN();
    for (int i = 0; i < 60; ++i) broken.update(100.0f);

    // The same sample again must not count as a stop or a second impact.
    Drive drive;
    for (int i = 0; i < 100; ++i) drive.update(static_cast<float>(i));
    const float before = drive.camera.motion().pull;
    drive.camera.step(&drive.car, kAll);
    require(std::fabs(drive.camera.motion().pull - before) < 0.02f, "a repeated sample does not brake the camera");

    // The drive goes away, as at the end of a race.
    for (int i = 0; i < 400; ++i) drive.camera.step(nullptr, kAll);
    require(still(drive.camera.motion()), "without a car the camera settles");

    Drive one, two;
    for (int i = 0; i < 200; ++i) {
        one.car.wheel[0].surface = two.car.wheel[0].surface = i % 3;
        const Motion a = one.update(static_cast<float>(i)), b = two.update(static_cast<float>(i));
        require(a.shake_x == b.shake_x && a.pull == b.pull && a.fov == b.fov, "the same drive moves the camera the same way");
    }
}

// The scene builder's cone has to open with the picture.
void test_cone() {
    double last = kAuthoredViewConeCos;
    for (float speed = 80.0f; speed <= 320.0f; speed += 10.0f) {
        const double fov = 40.0 + speed_fov(speed, kMaxSpeedFov);
        const double cone = lambo_view_cone_cos(kAuthoredViewConeCos, 40.0, fov);
        require(cone <= last, "the cone opens as the view widens");
        const double pi = 3.14159265358979323846;
        const double expected = std::tan(std::acos(kAuthoredViewConeCos)) * std::tan(fov * pi / 360.0) / std::tan(40.0 * pi / 360.0);
        require(std::fabs(std::tan(std::acos(cone)) - expected) < 1.0e-6, "by the same factor as the edge of the picture");
        last = cone;
    }
}
} // namespace

int main() {
    test_curve();
    test_stationary();
    test_pull_away();
    test_braking();
    test_shift();
    test_drift();
    test_shake();
    test_off();
    test_samples();
    test_cone();
    std::cout << "camera dynamics tests passed\n";
}
