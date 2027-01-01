#include "lambo_autopilot.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string_view>

#include "recomp.h"

namespace lambo::autopilot {
namespace {
constexpr float kSideGrip = 9.0f, kBraking = 7.0f;    // m/s2, well inside what every car can do
constexpr float kLookFor = 500.0f;                    // metres ahead, enough to stop from the highest speed

float away(const race::CoursePoint& a, float x, float z) { return std::hypot(a.x - x, a.z - z); }
} // namespace

Demand Driver::drive(const race::Car& car, const race::Course& course, bool reversed) {
    const auto& line = course.line;
    const int count = int(line.size());
    if (count < 8) return {};
    const int way = reversed ? -1 : 1;
    const auto at = [&](int index) -> const race::CoursePoint& { return line[std::size_t(((index % count) + count) % count)]; };
    // Near where it was, so that another part of the course that is close by does not count.
    const bool lost = nearest_ < 0 || revision_ != course.revision || away(at(nearest_), car.x, car.z) > 60.0f;
    revision_ = course.revision;
    int best = lost ? 0 : nearest_;
    for (int step = lost ? 0 : -6; step < (lost ? count : 12); ++step) {
        const int index = lost ? step : nearest_ + step * way;
        if (away(at(index), car.x, car.z) < away(at(best), car.x, car.z)) best = index;
    }
    nearest_ = ((best % count) + count) % count;

    const float speed = float(car.speed) / 3.6f;
    const float reach = std::clamp(speed * 0.55f, 9.0f, 40.0f);
    float allowed = 200.0f, travelled = 0.0f;
    race::CoursePoint target = at(nearest_ + way);
    bool aimed = false;
    for (int step = 1; step < count / 2 && travelled < kLookFor; ++step) {
        const auto &before = at(nearest_ + (step - 1) * way), &here = at(nearest_ + step * way);
        travelled += away(before, here.x, here.z);
        if (!aimed && travelled >= reach) { target = here; aimed = true; }
        // The turn over some waypoints, because one alone is rough.
        const auto &from = at(nearest_ + (step - 3) * way), &to = at(nearest_ + (step + 3) * way);
        const float in_x = here.x - from.x, in_z = here.z - from.z, out_x = to.x - here.x, out_z = to.z - here.z;
        const float turn = std::fabs(std::atan2(in_x * out_z - in_z * out_x, in_x * out_x + in_z * out_z));
        const float length = (std::hypot(in_x, in_z) + std::hypot(out_x, out_z)) / 2;
        if (length < 1.0f) continue;
        const float corner = kSideGrip * length / std::max(turn, 0.001f); // speed squared
        allowed = std::min(allowed, std::sqrt(corner + 2 * kBraking * std::max(0.0f, travelled - speed * 0.4f)));
    }
    const float to_x = target.x - car.x, to_z = target.z - car.z;
    // To the right of the car when it is positive.
    const float angle = std::atan2(car.forward_z * to_x - car.forward_x * to_z, car.forward_x * to_x + car.forward_z * to_z);
    Demand demand;
    demand.steering = int(std::clamp(angle * -260.0f, -80.0f, 80.0f));
    demand.brake = speed > allowed + 2.0f;
    demand.accelerate = !demand.brake && speed < allowed;
    return demand;
}

} // namespace lambo::autopilot

extern "C" void lambo_autopilot_tick(std::uint8_t* rdram) {
    static const bool on = [] { const char* text = std::getenv("LAMBO_AUTOPILOT"); return text && std::string_view(text) == "1"; }();
    if (!on) return;
    // Fragile bridge: the game's own copy of controller 1, an OSContPad: the buttons (16 bits)
    // and the stick's x and y (a byte each, right and up positive). Game thread, between the
    // read and its first use. Nothing changes outside a race and its results.
    constexpr auto at = [](std::uint32_t address) { return static_cast<gpr>(static_cast<std::int32_t>(address)); };
    constexpr gpr kPad = at(0x800A39E0u), kState = at(0x800CE6ACu);
    constexpr int kA = 0x8000, kB = 0x4000, kStart = 0x1000;
    static lambo::autopilot::Driver driver;
    static unsigned updates = 0;
    const int state = MEM_H(0, kState);
    ++updates;
    const lambo::race::Snapshot race = lambo::race::latest();
    const int own = race.player[0].car;
    const bool finished = state == 8 && race.valid && own >= 0 &&
        (race.phase == lambo::race::Finished || race.cars[std::size_t(own)].status == lambo::race::FinishedRace);
    if (state == 9 || state == 10 || finished) { // the results want a press, and not one that is held
        MEM_H(0, kPad) = static_cast<std::int16_t>(updates % 20 >= 3 ? 0 : finished ? kStart : kA);
        return;
    }
    if (state != 8) return;
    if (!race.valid || !race.course || race.pause.open || own < 0) return;
    if (race.phase != lambo::race::Racing) return;
    const lambo::autopilot::Demand demand = driver.drive(race.cars[std::size_t(own)], *race.course, race.reversed);
    MEM_H(0, kPad) = static_cast<std::int16_t>((demand.accelerate ? kA : 0) | (demand.brake ? kB : 0));
    MEM_B(2, kPad) = static_cast<std::int8_t>(race.mirrored ? -demand.steering : demand.steering);
}
