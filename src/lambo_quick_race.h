#pragma once
// One page that sets up a whole race: what can be chosen, and the request to the game.
// The page is src/ui/lambo_quick_race_view.cpp. docs/quick-race.md.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "../guest/launch_request.h"

namespace lambo::quick_race {

enum class Row { Mode, Circuit, Direction, Laps, Weather, Cars, Level, Car, Paint, Gearbox, Count };
constexpr int kRows = int(Row::Count);
const char* title(Row row);

// What the player may choose. Before the game has read the save, nothing counts as locked
// here; launch() checks again when the race starts.
struct Limits {
    bool known = false;                 // the save has been read
    unsigned progress = 0;              // the game's bits for what has been won
    bool all_cars = false;              // a cheat
    std::vector<std::string> courses;   // World Driver Championship, when it is on
};
Limits limits();                        // any thread

struct Request {
    std::array<int, LAUNCH_OPTION_COUNT> launch{};
    int course = 0;                     // from 1; 0 for a circuit of the game
    int weather = 0, cars = 0;          // settings; 0 cars leaves the setting
    bool mirrored = false;
    bool championship = false;  // a round of lambo_championship.h
};

class Setup {
public:
    Setup();
    void step(Row row, int direction, const Limits& limits);
    void settle(const Limits& limits);  // what is locked or gone gives way
    std::string value(Row row, const Limits& limits) const;
    bool enabled(Row row, const Limits& limits) const; // it matters in this kind of race
    int category() const;               // of the car, as in lambo_car_card.h
    int level() const { return at_[std::size_t(Row::Level)]; }
    Request request() const;
private:
    int count(Row row, const Limits& limits) const;
    int& at(Row row) { return at_[std::size_t(row)]; }
    int at(Row row) const { return at_[std::size_t(row)]; }
    std::array<int, kRows> at_{};
};

int model_of(int category, int paint); // the game's number of a car in one of its paints
bool car_open(int category, unsigned progress, bool all_cars);

// Any thread. The race begins as soon as the game can take it.
void start(const Request& request);
// The game thread, at the start of an update.
void tick(std::uint8_t* rdram);
// Any thread: a sentence for the player when something was still locked. Once.
std::string take_notice();

} // namespace lambo::quick_race
