#pragma once
// A championship that the player puts together: 3 to 12 rounds on any course, with their
// own direction, laps and weather. It is a row of single races; the port keeps the points.
// The page is src/ui/lambo_championship_view.cpp. docs/race-modes.md
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lambo_quick_race.h"

namespace lambo::championship {

constexpr int kFewestRounds = 3, kMostRounds = 12, kFewestCars = 2, kMostCars = 16, kMostLaps = 30;

struct Round {
    std::string track = "circuit-1"; // course::Key::track
    bool reversed = false, mirrored = false;
    int laps = 3;
    std::string weather = "Dry";    // a name of config::Choice::Weather
    bool operator==(const Round&) const = default;
};

struct Plan {
    std::vector<Round> rounds;
    int cars = 16, level = 0, car = 0, paint = 0; // car is a category of lambo_car_card.h
    bool manual = false;
    bool operator==(const Plan&) const = default;
};
Plan first_plan();              // the six circuits
// Everything in range, and no course that is not there.
void settle(Plan& plan, const std::vector<std::string>& courses, const std::vector<std::string>& weathers);

int points_for(int place);      // from 1

struct Standing {
    int entrant = 0;            // 0 is the player; the others keep their number all season
    int points = 0, gained = 0, place = 0; // place from 1, gained in the last round
    std::array<int, kMostCars> finishes{}; // how often in each place
};

class Season {
public:
    Season() = default;
    explicit Season(Plan plan) : plan_(std::move(plan)) {}
    const Plan& plan() const { return plan_; }
    int round() const { return int(results_.size()); } // the next one, from 0
    bool finished() const { return !plan_.rounds.empty() && round() >= int(plan_.rounds.size()); }
    bool started() const { return !results_.empty() && !finished(); }
    // Entrants in the order of the finish. False when it is not every entrant once.
    bool add_result(const std::vector<int>& order);
    int finish(int round, int entrant) const; // the place from 1, or 0 for a round to come
    // By points; then more wins, more second places and so on; then the last round.
    std::vector<Standing> standings() const;
    std::string write() const;
    static std::optional<Season> read(const std::string& text);
    bool operator==(const Season&) const = default;
private:
    Plan plan_;
    std::vector<std::vector<int>> results_;
};

// The page that builds a plan.
enum class Row { Rounds, Cars, Level, Car, Paint, Gearbox, Round, Circuit, Direction, Laps, Weather, Count };
constexpr int kRows = int(Row::Count);
const char* title(Row row);
struct Choices {                // what there is to choose from
    std::vector<std::string> courses, weathers;
    unsigned progress = 0;
    bool known = false, all_cars = false;
};
Choices choices();              // any thread

class Builder {
public:
    Builder() : plan_(first_plan()) {}
    explicit Builder(Plan plan) : plan_(std::move(plan)) {}
    void step(Row row, int direction, const Choices& choices);
    std::string value(Row row, const Choices& choices) const;
    void settle(const Choices& choices);
    const Plan& plan() const { return plan_; }
    int round() const { return round_; }
private:
    Plan plan_;
    int round_ = 0;
};
std::string round_text(const Round& round); // "CIRCUIT 2, REVERSE"

// The race of a round, for quick_race::start().
quick_race::Request race_of(const Plan& plan, int round, const Choices& choices);

std::string entrant_name(int entrant, const std::string& player); // the others have names of their own

// The season of this player, kept in championship.json. Any thread.
Season season();
void begin(const Plan& plan);   // a new season; its first race still has to be started
bool start_round();             // asks for the race of the next round; false when there is none
void race_launched(bool round); // a race is on its way: the one of a round, or another
void begin_planned();           // test runs: the season that LAMBO_CHAMPIONSHIP names, once
void menus_reached();           // the game shows its menus
bool take_finished_round();     // true once, when a round has counted and its results were seen
void forget();
} // namespace lambo::championship
