#pragma once
// Drives player 1 in test runs, so that a check can finish a race on any course, in any
// direction and at any tick rate without a recording. LAMBO_AUTOPILOT=1 turns it on.
// docs/automation-harness.md
#include "lambo_race_snapshot.h"

namespace lambo::autopilot {

struct Demand { int steering = 0; bool accelerate = false, brake = false; }; // steering -80 to 80, right is positive

class Driver {
public:
    // What to do now. The car follows the middle of the road and slows down for turns.
    Demand drive(const race::Car& car, const race::Course& course, bool reversed);
private:
    int nearest_ = -1;
    std::uint32_t revision_ = 0;
};

} // namespace lambo::autopilot

// Game thread, after the controllers are read: replaces the input of controller 1.
extern "C" void lambo_autopilot_tick(std::uint8_t* rdram);
