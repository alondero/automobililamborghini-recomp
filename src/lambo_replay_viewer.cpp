#include "lambo_replay_viewer.h"

#include <algorithm>
#include <cmath>

namespace lambo::viewer {
namespace {

constexpr float kDegree = 3.14159265358979323846f / 180;

Vec place(const pose::Pose& pose) { return {pose.real[pose::X], pose.real[pose::Y], pose.real[pose::Z]}; }
Vec operator+(const Vec& a, const Vec& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Vec operator-(const Vec& a, const Vec& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
float length(const Vec& a) { return std::hypot(a[0], a[1], a[2]); }

// From the target to an eye around it. Yaw 0 is on the side of +z, and pitch goes up.
Vec around(float yaw, float pitch, float distance) {
    const float flat = std::cos(pitch * kDegree) * distance;
    return {std::sin(yaw * kDegree) * flat, std::sin(pitch * kDegree) * distance, std::cos(yaw * kDegree) * flat};
}
float dead(float value) { return std::fabs(value) < 0.15f ? 0.0f : value; }
float whole_turn(float degrees) { return degrees - 360 * std::floor(degrees / 360); }
} // namespace

// ---- The tape -----------------------------------------------------------------------

void Tape::begin(std::vector<Entry> entries) {
    entries_ = std::move(entries);
    frames_.clear();
    total_ = 0;
}
void Tape::add(Frame frame) {
    if (entries_.empty() || frame.cars.size() != entries_.size()) return;
    frames_.push_back(std::move(frame));
    ++total_;
    if (frames_.size() > kLongest) frames_.pop_front();
}
void Tape::cut(std::size_t size) {
    while (total_ > size && !frames_.empty()) { frames_.pop_back(); --total_; }
    if (total_ > size) total_ = 0;
}
pose::Pose Tape::at(std::size_t car, double time) const {
    if (frames_.empty() || car >= entries_.size()) return {};
    time = std::clamp(time, 0.0, double(frames_.size() - 1));
    const auto first = std::size_t(time);
    const auto next = std::min(first + 1, frames_.size() - 1);
    return pose::between(frames_[first].cars[car], frames_[next].cars[car], float(time - double(first)));
}

const char* name(Camera camera) {
    constexpr std::array names{"TRACKSIDE", "CHASE", "ORBIT", "HOOD"};
    return camera < Camera::Count ? names[std::size_t(camera)] : "";
}

// ---- Trackside ----------------------------------------------------------------------

void Trackside::build(const race::Course& course) {
    constexpr float kApart = 130;   // metres of road for each camera
    constexpr float kAside = 20;    // from the middle of the road; the walls hold the camera in
    revision_ = course.revision;
    line_ = course.line;
    stands_.clear();
    stand_of_.assign(line_.size(), 0);
    const int count = int(line_.size());
    if (count < 8) return;
    const auto at = [&](int i) -> const race::CoursePoint& { return line_[std::size_t(((i % count) + count) % count)]; };
    float total = 0;
    std::vector<float> run(line_.size());
    for (int i = 0; i < count; ++i) { run[std::size_t(i)] = total; total += std::hypot(at(i + 1).x - at(i).x, at(i + 1).z - at(i).z); }
    const int stands = std::max(1, int(total / kApart));
    const float part = total / float(stands);
    for (int s = 0; s < stands; ++s) {
        // In the middle of its part, so that a car comes toward it and then drives away.
        const float middle = (float(s) + 0.5f) * part;
        const int i = int(std::upper_bound(run.begin(), run.end(), middle) - run.begin()) - 1;
        const auto &before = at(i - 2), &here = at(i), &after = at(i + 2);
        const float in_x = here.x - before.x, in_z = here.z - before.z, out_x = after.x - here.x, out_z = after.z - here.z;
        // On the outside of a curve, where the whole of it can be seen.
        const float side = in_x * out_z - in_z * out_x > 0 ? 1.0f : -1.0f;
        float along_x = after.x - before.x, along_z = after.z - before.z;
        const float long_ = std::max(0.01f, std::hypot(along_x, along_z));
        along_x /= long_;
        along_z /= long_;
        stands_.push_back({here.x + along_z * kAside * side, here.z - along_x * kAside * side});
    }
    for (int i = 0; i < count; ++i) stand_of_[std::size_t(i)] = std::min(int(run[std::size_t(i)] / part), stands - 1);
}
int Trackside::stand_for(float x, float z) const {
    int best = -1;
    float nearest = 0;
    for (std::size_t i = 0; i < line_.size(); ++i) {
        const float away = std::hypot(line_[i].x - x, line_[i].z - z);
        if (best < 0 || away < nearest) { best = int(i); nearest = away; }
    }
    return best < 0 || stands_.empty() ? -1 : stand_of_[std::size_t(best)];
}
Vec Trackside::place(int stand) const {
    const Stand& s = stands_[std::size_t(std::clamp(stand, 0, int(stands_.size()) - 1))];
    // Not all of them at one height: some look down on the road, some are low beside it.
    constexpr std::array heights{260.0f, 420.0f, 150.0f};
    return {s.x * 100, heights[std::size_t(stand) % heights.size()], s.z * 100};
}

// ---- The viewer ---------------------------------------------------------------------

void Viewer::open(Mode mode, const Tape& tape, int car, std::uint16_t held) {
    *this = {};
    if (tape.size() == 0 || tape.entries().empty()) return;
    car_ = std::clamp(car, 0, int(tape.entries().size()) - 1);
    held_ = held;
    cut_ = true;
    if (mode == Mode::Photo) {
        // The moment of the pause, from where the player saw it.
        time_ = double(tape.size() - 1);
        camera_ = Camera::Chase;
        mode_ = Mode::Replay;
        shot_ = aim(tape, nullptr);
        enter_photo(tape);
        from_ = Mode::Off;
    } else {
        mode_ = mode;
        // A long race is rather seen from its end than from its start.
        constexpr double kFirst = 60 * kUpdatesPerSecond;
        time_ = std::max(0.0, double(tape.size() - 1) - kFirst);
    }
}

void Viewer::enter_photo(const Tape& tape) {
    const pose::Pose car = tape.at(std::size_t(car_), time_);
    photo_ = {};
    Vec eye = shot_.eye;
    if (shot_.hood || shot_.above_ground || length(eye - place(car)) > 1500) {
        // From the front and the side, as cars are photographed.
        const float facing = std::atan2(car.real[pose::FacingX], car.real[pose::FacingZ]) / kDegree;
        photo_.yaw = whole_turn(facing + 35);
        photo_.pitch = 10;
        photo_.distance = 650;
    } else {
        const Vec from = eye - (place(car) + Vec{0, 60, 0});
        photo_.distance = std::clamp(length(from), 200.0f, 2000.0f);
        photo_.yaw = whole_turn(std::atan2(from[0], from[2]) / kDegree);
        photo_.pitch = std::clamp(std::asin(std::clamp(from[1] / std::max(1.0f, length(from)), -1.0f, 1.0f)) / kDegree, -5.0f, 80.0f);
    }
    from_ = mode_;
    mode_ = Mode::Photo;
}

void Viewer::step(const Input& input, const Tape& tape, const race::Course* course, bool mirrored) {
    if (mode_ == Mode::Off) return;
    cut_ = false;
    const auto pressed = std::uint16_t(input.held & ~held_);
    held_ = input.held;
    quiet_ = input.held || dead(input.x) != 0 || dead(input.y) != 0 ? 0 : quiet_ + 1;
    Input seen = input;
    if (mirrored) seen.x = -seen.x;
    if (mode_ == Mode::Photo) step_photo(pressed, seen);
    else step_replay(pressed, seen, tape);
    if (course && course->revision != trackside_.revision()) trackside_.build(*course);
    shot_ = aim(tape, course);
}

void Viewer::step_replay(std::uint16_t pressed, const Input& input, const Tape& tape) {
    const double last = double(tape.size() - 1);
    if (pressed & kB) { leaving_ = true; return; }
    if (pressed & (kZ | kStart)) { enter_photo(tape); return; }
    if (pressed & kA) {
        if (!playing_ && time_ >= last) { time_ = 0; cut_ = true; }
        playing_ = !playing_;
    }
    if (pressed & kR) { camera_ = Camera((int(camera_) + 1) % int(Camera::Count)); cut_ = true; }
    if (pressed & kL) { car_ = (car_ + 1) % int(tape.entries().size()); cut_ = true; }
    if (pressed & kUp) speed_ = std::min(speed_ + 1, int(kSpeeds.size()) - 1);
    if (pressed & kDown) speed_ = std::max(speed_ - 1, 0);

    // One press is five seconds. Held, it runs through the race.
    const int skip = (input.held & kRight ? 1 : 0) - (input.held & kLeft ? 1 : 0);
    repeat_ = skip ? repeat_ + 1 : 0;
    const float stick = camera_ == Camera::Orbit ? 0 : dead(input.x);
    if (pressed & (kLeft | kRight)) { time_ += 5 * kUpdatesPerSecond * skip; cut_ = true; }
    else if (repeat_ > 15) { time_ += 12 * skip; cut_ = true; }
    else if (stick != 0) { time_ += stick * 12; cut_ = true; }
    else if (playing_) time_ += kSpeeds[std::size_t(speed_)];
    time_ = std::clamp(time_, 0.0, last);
    if (playing_ && time_ >= last) playing_ = false;

    if (camera_ == Camera::Orbit) {
        const float x = dead(input.x), y = dead(input.y);
        orbit_yaw_ = whole_turn(orbit_yaw_ + (x != 0 ? x * 4 : playing_ ? 0.5f : 0.0f));
        orbit_pitch_ = std::clamp(orbit_pitch_ + y * 2, 2.0f, 60.0f);
    }
}

void Viewer::step_photo(std::uint16_t pressed, const Input& input) {
    if (pressed & kB) {
        if (from_ == Mode::Off) leaving_ = true;
        else { mode_ = from_; cut_ = true; }
        return;
    }
    if (pressed & kA) shutter_ = true;
    if (pressed & (kZ | kStart)) photo_.panel = !photo_.panel;
    const auto held = [&](Button button) { return (input.held & button) != 0; };
    photo_.yaw = whole_turn(photo_.yaw + dead(input.x) * 3);
    photo_.pitch = std::clamp(photo_.pitch + dead(input.y) * 2, -5.0f, 80.0f);
    photo_.distance = std::clamp(photo_.distance * (1 + 0.03f * float(held(kR) - held(kL))), 150.0f, 2500.0f);

    // The C buttons move the point in the middle of the picture, never far from the car.
    const float right = 8 * float(held(kCRight) - held(kCLeft)), up = 8 * float(held(kCUp) - held(kCDown));
    Vec& pan = photo_.pan;
    pan = {pan[0] + std::cos(photo_.yaw * kDegree) * right, std::clamp(pan[1] + up, -60.0f, 400.0f), pan[2] - std::sin(photo_.yaw * kDegree) * right};
    if (const float away = std::hypot(pan[0], pan[2]); away > 500) { pan[0] *= 500 / away; pan[2] *= 500 / away; }

    if (!photo_.panel) return;
    if (pressed & kUp) photo_.row = (photo_.row + Photo::kRows - 1) % Photo::kRows;
    if (pressed & kDown) photo_.row = (photo_.row + 1) % Photo::kRows;
    const int step = int(held(kRight)) - int(held(kLeft));
    repeat_ = step ? repeat_ + 1 : 0;
    if (repeat_ != 1 && (repeat_ < 10 || repeat_ % 2)) return;
    if (photo_.row == Photo::View) photo_.view = std::clamp(photo_.view + float(step) * 2, 10.0f, 90.0f);
    if (photo_.row == Photo::Tilt) photo_.tilt = std::clamp(photo_.tilt + float(step), -45.0f, 45.0f);
    if (photo_.row == Photo::Blur) photo_.blur = std::clamp(photo_.blur + step, 0, 10);
}

Shot Viewer::aim(const Tape& tape, const race::Course* course) {
    const pose::Pose car = tape.at(std::size_t(car_), time_);
    const Vec at = place(car);
    Shot out;
    if (mode_ == Mode::Photo) {
        out.target = at + Vec{0, 60, 0} + photo_.pan;
        out.eye = out.target + around(photo_.yaw, photo_.pitch, photo_.distance);
        out.view = photo_.view;
        out.roll = photo_.tilt;
        return out;
    }
    // Without the course there is no road to stand beside.
    Camera camera = camera_;
    if (camera == Camera::Trackside && (!course || trackside_.empty())) camera = Camera::Chase;
    switch (camera) {
    case Camera::Trackside: {
        const int stand = trackside_.stand_for(at[0] / 100, at[2] / 100);
        if (stand != stand_) { stand_ = stand; cut_ = true; }
        out.eye = trackside_.place(stand);
        out.above_ground = true;
        out.target = at + Vec{0, 70, 0};
        // The car keeps its size in the picture while it comes closer.
        const float away = std::max(100.0f, std::hypot(out.eye[0] - at[0], out.eye[2] - at[2]));
        out.view = std::clamp(2 * std::atan(330 / away) / kDegree, 9.0f, 55.0f);
        break;
    }
    case Camera::Orbit:
        out.target = at + Vec{0, 60, 0};
        out.eye = out.target + around(orbit_yaw_, orbit_pitch_, 720);
        break;
    case Camera::Hood:
        out.hood = true;
        out.view = 52;
        break;
    default: {
        // Where the car has gone in the last moments, so that it can turn in the picture.
        float x = 0, z = 0;
        for (int back = 0; back <= 12; ++back) {
            const pose::Pose then = tape.at(std::size_t(car_), time_ - back);
            x += then.real[pose::FacingX];
            z += then.real[pose::FacingZ];
        }
        const float long_ = std::max(0.001f, std::hypot(x, z));
        x /= long_;
        z /= long_;
        out.eye = at + Vec{-x * 560, 185, -z * 560};
        out.target = at + Vec{x * 150, 95, z * 150};
        out.view = 50;
        break;
    }
    }
    return out;
}

} // namespace lambo::viewer
