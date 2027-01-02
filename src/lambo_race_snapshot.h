#pragma once
// What the port's own display and sound need to know about the race, copied out of the
// guest once per game update. Readers on other threads get a copy and never see guest
// memory. docs/modern-hud.md.
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lambo::race {

inline constexpr int kPlayers = 4, kCars = 16, kNotices = 25;
inline constexpr int kFirstComputerChannel = 5;
inline constexpr int kTurnSigns = 6, kPitSigns = 2; // three curves to each side; the pit lane on the left and on the right

enum Mode { TimeTrial, Arcade, SingleRace, Championship, Demo };
enum Phase { Intro, Leaving, Countdown, Racing, TimeOut, Finished };
enum Status { Running, FinishedRace, OutOfTime, EnteringPit };

// A time as the game keeps it, in ticks of 1/60 second; negative when there is none.
inline constexpr int kNoTime = -1;
inline constexpr int kTicksPerSecond = 60;

struct Car {
    bool present = false;
    int channel = 0;            // 1 to 4 are players, 5 and more computer cars
    int rank = 0, place = 0;    // now, and when it finished
    int lap = 0;
    int status = Running;
    int category = 0;           // docs/CAR_DIFFERENCES.md
    int speed = 0;              // km/h
    float progress = 0;         // percent of a lap, 100 for each lap
    float x = 0, z = 0;         // metres
    float forward_x = 0, forward_z = 1;
    bool in_tunnel = false, in_pit = false;
};

// A pit stop's little game: stop the pressure below the limit, then turn the stick.
struct Pit {
    enum Stage { Enter, WaitForFuel, Fuel, Tires, Exit };
    int stage = Enter;
    float pressure = 0, limit = 0;  // share of the scale; more than the limit spills
    float tank = 0;                 // 0 to 1
    float turns = 0;                // 0 to 1, for the tires that are being fitted
    bool spilling = false;
    std::array<bool, 4> fitted{};
};

struct Player {
    int car = -1;               // index into Snapshot::cars
    std::string name;
    int engine_speed = 0, shift_speed = 0; // rev/min
    int gear = 0;               // 0 is neutral
    float throttle = 0, brake = 0; // 0 to 1
    std::array<float, 4> tire{1, 1, 1, 1}; // 1 is new and 0 worn out, by wheel
    Pit pit;
    float fuel = 0;             // percent
    int notice = 0;             // a word of guest/race_words.h, or 0
    int turn_sign = 0, pit_sign = 0; // while they show; the game's picture number plus 1
    int lap_ticks = kNoTime, last_ticks = kNoTime, best_ticks = kNoTime, race_ticks = kNoTime, pit_ticks = kNoTime;
    bool lap_shown = false;     // the game shows the last lap time for some seconds
};

struct PauseMenu {
    bool open = false;
    int cursor = 0;
    std::array<bool, 8> entry{}; // in the order of the enum in guest/hud_dispatch.h
};

struct CoursePoint { float x = 0, z = 0; }; // metres
struct Course {
    std::uint32_t revision = 0;
    std::vector<CoursePoint> line;              // closed, in the racing direction of waypoints
    std::vector<std::vector<CoursePoint>> pits; // open
    CoursePoint finish, finish_along;           // the line across the road, and the way through it
    CoursePoint low, high;                      // bounds
};

// The car of an earlier lap in a time trial. docs/ghosts-and-replay.md
struct GhostCar {
    bool present = false;
    float x = 0, z = 0;             // metres
    std::optional<double> gap;      // seconds that the player is behind it; negative in front
    int ticks = 0;                  // its lap time
    std::string driver;
};

struct Snapshot {
    bool valid = false;         // a race runs, and it is not the demo's
    std::uint64_t update = 0;   // counts the snapshots of the process
    double clock = 0;           // seconds raced; stands still in a pause
    int race = 0;               // counts the races of the process
    int mode = SingleRace, phase = Racing;
    int players = 1, field = 0, laps = 0, circuit = 0;
    bool reversed = false, mirrored = false, side_by_side = false, pit_stops = false, mph = false, imported_course = false;
    int arcade_seconds = 0;
    int record_ticks = kNoTime; // the lap record of the circuit
    int start_ticks = 0;        // 100 THREE, 150 TWO, 200 ONE, 250 GO
    float brightness = 1;       // 0 while the screen is black
    PauseMenu pause;
    bool viewing = false;       // the pause menu's look at the cars; nothing covers the picture
    int cars_present = 0;
    std::array<Car, kCars> cars{};
    std::array<Player, kPlayers> player{};
    GhostCar ghost;
    std::shared_ptr<const Course> course;
};

Snapshot read_snapshot(std::uint8_t* rdram);    // game thread; clock, race and course are left empty
std::shared_ptr<Course> read_course(std::uint8_t* rdram);

void publish(std::uint8_t* rdram);              // game thread, once per update
void show_ghost(const GhostCar& ghost);         // game thread; stays until the next call
Snapshot latest();                              // any thread

} // namespace lambo::race
