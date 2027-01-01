// The tape of a race, the controls of the replay and the photo mode, and their cameras.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "lambo_replay_viewer.h"

using namespace lambo;
using namespace lambo::viewer;

namespace {
int failures = 0;
void check(bool condition, const std::string& message) {
    if (condition) return;
    ++failures;
    std::fprintf(stderr, "FAIL %s\n", message.c_str());
}

// Two cars on a ring of 200 m radius, one metre each update; the second is ten metres behind.
constexpr float kRadius = 20000;
pose::Pose on_ring(float metres) {
    pose::Pose pose;
    const float angle = metres * 100 / kRadius;
    pose.real[pose::X] = std::sin(angle) * kRadius;
    pose.real[pose::Y] = 1000;
    pose.real[pose::Z] = std::cos(angle) * kRadius;
    pose.real[pose::FacingX] = std::cos(angle);
    pose.real[pose::FacingZ] = -std::sin(angle);
    return pose;
}
Tape tape_of(int updates) {
    Tape tape;
    tape.begin({{3, 1, 0, true, "DRIVER 1"}, {7, 2, 1, false, "CPU 1"}});
    for (int i = 0; i < updates; ++i) tape.add({{on_ring(float(i)), on_ring(float(i - 10))}, nullptr});
    return tape;
}
race::Course ring() {
    race::Course course;
    course.revision = 1;
    for (int i = 0; i < 180; ++i) {
        const float angle = float(i) * 2 * 3.14159265f / 180;
        course.line.push_back({std::sin(angle) * kRadius / 100, std::cos(angle) * kRadius / 100});
    }
    return course;
}
float distance(const Vec& a, const Vec& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }
Vec place(const pose::Pose& pose) { return {pose.real[pose::X], pose.real[pose::Y], pose.real[pose::Z]}; }
} // namespace

int main() {
    const race::Course course = ring();
    {
        Tape tape = tape_of(100);
        check(tape.at(0, 40) == on_ring(40), "a whole update is given back bit for bit");
        const Vec between = place(tape.at(0, 40.25));
        check(std::fabs(distance(between, place(on_ring(40))) - 25) < 0.5f, "and a quarter update is a quarter of the way");
        check(tape.at(1, 1000) == on_ring(89) && tape.at(0, -5) == on_ring(0), "a time outside the tape is its end");
        check(tape.at(9, 1) == pose::Pose{} && Tape().at(0, 0) == pose::Pose{}, "a car that is not there is nowhere");
        tape.add({{on_ring(1)}, nullptr});
        check(tape.size() == 100, "another number of cars is not taken");
        tape.cut(60);
        check(tape.size() == 60 && tape.at(0, 59) == on_ring(59), "a loaded state goes on from its own time");
        tape.cut(100);
        check(tape.size() == 60, "one from later changes nothing");
        for (std::size_t i = 0; i < kLongest; ++i) tape.add({{on_ring(float(i)), on_ring(0)}, nullptr});
        check(tape.size() == kLongest && tape.total() == kLongest + 60 && tape.at(0, 0) == on_ring(0), "a long race keeps its last ten minutes");
        tape.cut(30);
        check(tape.size() == 0, "a state from before them leaves nothing");
    }
    const Tape tape = tape_of(300);
    const auto press = [&](Viewer& viewer, std::uint16_t button, int held = 1) {
        for (int i = 0; i < held; ++i) viewer.step({button, 0, 0}, tape, &course, false);
        viewer.step({}, tape, &course, false);
    };
    {
        Viewer viewer;
        viewer.open(Mode::Replay, Tape(), 0, 0);
        check(viewer.mode() == Mode::Off, "nothing recorded gives no replay");
        viewer.open(Mode::Replay, tape, 0, kA);
        viewer.step({kA, 0, 0}, tape, &course, false);
        check(viewer.playing() && viewer.time() == 1, "the button that opened it does not pause it");
        Viewer quiet = viewer;
        check(quiet.bar(), "the controls are there at first");
        for (int i = 0; i < 150; ++i) quiet.step({}, tape, &course, false);
        check(!quiet.bar(), "and leave when nothing is pressed");
        quiet.step({kDown, 0, 0}, tape, &course, false);
        check(quiet.bar(), "a button brings them back");
        press(viewer, kDown);
        check(viewer.rate() == 0.5 && viewer.time() == 2, "half speed");
        press(viewer, kDown);
        press(viewer, kDown);
        check(viewer.rate() == 0.25, "a quarter is the slowest");
        press(viewer, kA);
        const double stopped = viewer.time();
        press(viewer, 0, 5);
        check(!viewer.playing() && viewer.rate() == 0 && viewer.time() == stopped, "a pause");
        press(viewer, kRight);
        check(viewer.time() == stopped + 150, "five seconds on");
        press(viewer, kLeft);
        check(viewer.time() == stopped, "and back");
        press(viewer, kRight, 60);
        check(viewer.time() == 299, "held, it runs to the end and not past it");
        press(viewer, kA);
        check(viewer.playing() && viewer.time() < 2, "play at the end starts again");
        viewer.step({0, 1, 0}, tape, &course, false);
        check(viewer.time() > 12 && viewer.time() < 15, "the stick winds");
        press(viewer, kL);
        check(viewer.car() == 1 && viewer.mode() == Mode::Replay, "another car");
        press(viewer, kL);
        check(viewer.car() == 0, "and the first again");
        press(viewer, kB);
        check(viewer.leaving(), "back to the race");
    }
    {
        Viewer viewer;
        viewer.open(Mode::Replay, tape, 0, 0);
        int cuts = 0, stands = 0;
        Vec last{};
        for (int i = 0; i < 290; ++i) {
            viewer.step({}, tape, &course, false);
            const Shot& shot = viewer.shot();
            const Vec car = place(tape.at(0, viewer.time()));
            check(shot.above_ground && std::hypot(shot.eye[0] - car[0], shot.eye[2] - car[2]) < 9000, "a trackside camera is near the car");
            check(std::hypot(shot.eye[0], shot.eye[2]) > kRadius, "on the outside of the curve");
            check(shot.view >= 9 && shot.view <= 55, "the zoom has limits");
            if (shot.eye != last) { ++stands; if (i) cuts += viewer.cut(); }
            last = shot.eye;
        }
        check(stands >= 3 && cuts == stands - 1, "each change of place is a cut, and there are " + std::to_string(stands));
        press(viewer, kR);
        check(viewer.camera() == Camera::Chase, "the chase camera");
        const Vec car = place(tape.at(0, viewer.time()));
        const pose::Pose pose = tape.at(0, viewer.time());
        const Vec from{car[0] - viewer.shot().eye[0], 0, car[2] - viewer.shot().eye[2]};
        check((from[0] * pose.real[pose::FacingX] + from[2] * pose.real[pose::FacingZ]) > 500, "is behind the car");
        press(viewer, kR);
        const float yaw = std::atan2(viewer.shot().eye[0] - car[0], viewer.shot().eye[2] - car[2]);
        for (int i = 0; i < 20; ++i) viewer.step({0, 1, 0}, tape, &course, false);
        check(viewer.camera() == Camera::Orbit && std::fabs(std::atan2(viewer.shot().eye[0] - car[0], viewer.shot().eye[2] - car[2]) - yaw) > 0.5f, "the stick turns the orbit camera");
        press(viewer, kR);
        check(viewer.shot().hood, "the hood camera");
        press(viewer, kR);
        check(viewer.camera() == Camera::Trackside, "and around");
        viewer.step({}, tape, nullptr, false);
        check(!viewer.shot().above_ground, "without a course the chase camera stands in");
    }
    {
        Viewer viewer;
        viewer.open(Mode::Photo, tape, 0, 0);
        check(viewer.mode() == Mode::Photo && viewer.time() == 299, "a photo from the pause is of this moment");
        const Vec car = place(tape.at(0, 299));
        for (const Input& input : {Input{0, 1, 1}, {0, -1, -1}, {kL, 0, 0}, {kR, 0, 0}, {std::uint16_t(kCUp | kCRight), 0, 0}, {std::uint16_t(kCDown | kCLeft), 0, 0}})
            for (int i = 0; i < 400; ++i) {
                viewer.step(input, tape, &course, false);
                const Shot& shot = viewer.shot();
                check(viewer.time() == 299, "time stands still");
                check(distance(shot.target, car) < 700 && distance(shot.eye, car) < 3300, "the camera stays near the car");
                check(std::hypot(shot.eye[0] - shot.target[0], shot.eye[2] - shot.target[2]) > 20, "and never looks straight down");
            }
        press(viewer, kRight, 200);
        check(viewer.shot().view == 90, "the widest view");
        press(viewer, kLeft, 400);
        check(viewer.shot().view == 10, "the longest lens");
        press(viewer, kDown);
        press(viewer, kLeft, 400);
        check(viewer.shot().roll == -45, "tilt has limits");
        press(viewer, kDown);
        press(viewer, kRight, 400);
        check(viewer.photo().blur == 10, "so has the blur");
        check(!viewer.take_shutter(), "no picture yet");
        press(viewer, kA);
        check(viewer.take_shutter() && !viewer.take_shutter(), "one press is one picture");
        press(viewer, kZ);
        check(!viewer.photo().panel, "the panel hides");
        press(viewer, kB);
        check(viewer.leaving(), "back to the pause menu");

        viewer.open(Mode::Replay, tape, 1, 0);
        press(viewer, 0, 30);
        const double time = viewer.time();
        press(viewer, kZ);
        check(viewer.mode() == Mode::Photo && viewer.time() == time, "a photo from the replay");
        press(viewer, kB);
        check(viewer.mode() == Mode::Replay && !viewer.leaving() && viewer.car() == 1, "goes back to the replay");

        viewer.open(Mode::Photo, tape, 0, 0);
        Viewer other = viewer;
        viewer.step({0, 1, 0}, tape, &course, false);
        other.step({0, -1, 0}, tape, &course, true);
        check(viewer.photo().yaw == other.photo().yaw, "in a mirrored picture the stick still goes where it points");
    }
    std::puts(failures ? "replay viewer: failed" : "replay viewer: all checks passed");
    return failures != 0;
}
