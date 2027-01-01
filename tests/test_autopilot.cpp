// The driver of test runs goes around a course in both directions. src/lambo_autopilot.cpp
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "lambo_autopilot.h"

namespace lambo::race { Snapshot latest() { return {}; } }

int main() {
    lambo::race::Course course;
    course.revision = 1;
    constexpr int kPoints = 200;
    for (int i = 0; i < kPoints; ++i) {     // two straights and a tight and a wide end
        const float turn = float(i) * 6.2831853f / kPoints;
        course.line.push_back({300 * std::cos(turn) + 60 * std::cos(2 * turn), 110 * std::sin(turn)});
    }
    int failures = 0;
    for (const bool reversed : {false, true}) {
        lambo::autopilot::Driver driver;
        lambo::race::Car car;
        car.x = course.line[0].x, car.z = course.line[0].z;
        float heading = reversed ? 3.1415927f : 0.0f, speed = 0, farthest = 0, fastest = 0;
        int passed = 0, last = 0;
        constexpr float kStep = 1.0f / 30;
        for (int update = 0; update < 30 * 120; ++update) {
            car.forward_x = std::sin(heading), car.forward_z = std::cos(heading);
            car.speed = int(speed * 3.6f);
            const auto demand = driver.drive(car, course, reversed);
            speed = std::clamp(speed + (demand.accelerate ? 7.0f : demand.brake ? -9.0f : -1.0f) * kStep, 0.0f, 80.0f);
            // The game turns to the side where the heading gets smaller for a stick to the right.
            heading -= float(demand.steering) / 80 * std::min(0.9f, 12.0f / std::max(speed, 1.0f)) * kStep;
            car.x += std::sin(heading) * speed * kStep, car.z += std::cos(heading) * speed * kStep;
            int nearest = 0;
            float away = 1e9f;
            for (int i = 0; i < kPoints; ++i)
                if (const float d = std::hypot(course.line[std::size_t(i)].x - car.x, course.line[std::size_t(i)].z - car.z); d < away) away = d, nearest = i;
            farthest = std::max(farthest, away), fastest = std::max(fastest, speed);
            int moved = nearest - last;
            if (moved > kPoints / 2) moved -= kPoints;
            if (moved < -kPoints / 2) moved += kPoints;
            passed += reversed ? -moved : moved, last = nearest;
        }
        std::printf("reversed=%d laps=%.2f farthest=%.1f m fastest=%.0f m/s\n", reversed, double(passed) / kPoints, farthest, fastest);
        if (passed < 2 * kPoints || farthest > 7 || fastest < 25) ++failures;
    }
    if (failures) std::fprintf(stderr, "the autopilot leaves the road or is too slow\n");
    return failures != 0;
}
