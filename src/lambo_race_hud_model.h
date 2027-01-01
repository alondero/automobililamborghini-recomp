#pragma once
// The numbers behind the native race display. Plain arithmetic on race snapshots: no
// guest memory, no drawing and no clock of its own. docs/modern-hud.md.
#include <array>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "lambo_race_snapshot.h"

namespace lambo::race_hud {

std::string format_time(int ticks);         // 1:23.45, or --:--.-- without a time
std::string format_delta(double seconds);   // +0.34 or -1.20
int shown_speed(int kmh, bool mph);         // as the game rounds it

// Five steps of lights below the speed at which the automatic gearbox shifts, and
// `flash` above it.
inline constexpr int kShiftLights = 5;
struct ShiftLights { int lit = 0; bool flash = false; };
ShiftLights shift_lights(int engine_speed, int shift_speed);

// Time against the driver's best lap of this session, at the same place on the course.
class DeltaTracker {
public:
    void update(const race::Snapshot& snapshot, const race::Player& player, const race::Car& car);
    std::optional<double> delta() const { return delta_; }           // now; seconds, negative is faster
    std::optional<double> last_lap_delta() const { return last_lap_; } // of the lap that just ended
private:
    static constexpr int kSteps = 200;      // of half a percent
    using Trace = std::array<float, kSteps + 1>;
    struct Reference { Trace trace{}; int ticks = 0; };
    using Key = std::pair<std::uint32_t, bool>; // course and direction
    std::map<Key, Reference> references_;
    Trace trace_{};
    int filled_ = 0, race_ = 0, lap_ = 0;
    float position_ = 0, time_ = 0;
    std::optional<double> delta_, last_lap_;
};

// Time between cars, from when each one passed the same place.
class GapTracker {
public:
    void update(const race::Snapshot& snapshot);
    // How far car `behind` is behind car `ahead`; nothing before both passed a common place.
    std::optional<double> seconds(int behind, int ahead) const;
private:
    int race_ = 0;
    double clock_ = 0;
    std::array<std::vector<float>, race::kCars> passed_; // clock at each percent of the race
    std::array<int, race::kCars> first_{};
    std::array<float, race::kCars> progress_{};
};

struct Standing {
    int car = 0, position = 0;
    bool player = false, focus = false, finished = false, in_pit = false;
    std::string name;
    std::string gap;                        // to the focused car: +1.2, -0.8, +1 LAP
};
// In race order. `rows` limits the list to the leader and the cars around `focus`.
std::vector<int> race_order(const race::Snapshot& snapshot);
std::vector<Standing> standings(const race::Snapshot& snapshot, const GapTracker& gaps, int focus, int rows);
std::string car_name(int category);

// Cars close to `focus`. x is to the right and y ahead, 1 at the edge of the radar.
inline constexpr float kRadarMetres = 15.0f, kRadarFadeMetres = 22.0f;
struct Blip { int car = 0; float x = 0, y = 0, angle = 0, strength = 0; };
std::vector<Blip> radar(const race::Snapshot& snapshot, int focus);

// Fits the course into a box, north up. The box's origin is its top left corner.
class MapFit {
public:
    MapFit() = default;
    MapFit(const race::Course& course, float width, float height, float margin, bool mirrored = false);
    race::CoursePoint operator()(float x, float z) const { return {center_x_ - (x - course_x_) * across_, center_y_ - (z - course_z_) * scale_}; }
    float scale() const { return scale_; }
private:
    float across_ = 0, scale_ = 0, center_x_ = 0, center_y_ = 0, course_x_ = 0, course_z_ = 0;
};

} // namespace lambo::race_hud
