// The port's own book of records and the championship that a player puts together:
// src/lambo_records*.cpp, src/lambo_course_key.cpp and src/lambo_championship*.cpp.
// docs/race-modes.md
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <numeric>
#include <optional>
#include <set>
#include <string>

#include "lambo_championship.h"
#include "lambo_cheats.h"
#include "lambo_config.h"
#include "lambo_guest_calls.h"
#include "lambo_log.h"
#include "lambo_race_snapshot.h"
#include "lambo_records.h"
#include "lambo_vehicle.h"

void lambo_records_tick(std::uint8_t* rdram);
std::optional<lambo::course::Key> ghost_course;
void lambo_ghost_lap_done(int, int, const std::optional<lambo::course::Key>& course) { ghost_course = course; }

namespace {
int failures = 0;
void check(bool condition, const std::string& message) {
    if (!condition) { std::fprintf(stderr, "FAIL %s\n", message.c_str()); ++failures; }
}
std::filesystem::path folder;
lambo::course::Key course_now{"circuit-1", false, false, 30};
bool one_rate = true;           // in this lap and race
std::optional<lambo::course::Key> lap_course; // when it is not that of the race
lambo::race::Snapshot race_now;
bool freeze = false;
int weather_now = 2, mirrored_now = 1, cars_now = 7;
lambo::quick_race::Request started;
int starts = 0;
constexpr const char* kWeather[]{"Dry", "Sunset", "Night"};
std::vector<std::string> courses;
std::string read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}
}

// What the rest of the port answers.
namespace lambo::config {
std::filesystem::path app_config_dir() { return folder; }
bool car_select_info() { return false; }
std::span<const char* const> choice_names(Choice) { return kWeather; }
int choice(Choice which) { return which == Choice::Mirrored ? mirrored_now : weather_now; }
void set_choice(Choice which, int value) { (which == Choice::Mirrored ? mirrored_now : weather_now) = value; }
int race_cars() { return cars_now; }
void set_race_cars(int count) { cars_now = count; }
}
namespace lambo::cheats { bool enabled(Cheat cheat) { return cheat == Cheat::FreezeLapTimers && freeze; } }
namespace lambo::course {
Key now(std::uint8_t*) { return course_now; }
std::optional<Key> of_lap(std::uint8_t*, int) { return !one_rate ? std::nullopt : lap_course ? lap_course : course_now; }
std::optional<Key> of_race(std::uint8_t*) { return one_rate ? std::optional(course_now) : std::nullopt; }
void lap_over(std::uint8_t*, int) {}
}
namespace lambo::race {
Snapshot read_snapshot(std::uint8_t*) { return race_now; }
Snapshot latest() { return race_now; }
}
namespace lambo::quick_race {
Limits limits() { return {true, 0x02, false, courses}; }
int model_of(int category, int paint) { return category * 10 + paint; }
void start(const Request& request) {
    started = request;
    ++starts;
    config::set_choice(config::Choice::Weather, request.weather);
    config::set_choice(config::Choice::Mirrored, request.mirrored);
    config::set_race_cars(request.cars);
}
bool car_open(int category, unsigned, bool all) { return all || category == 0 || category == 4 || category == 3; }
}

using namespace lambo;

namespace {
int record_asked() {
    recomp_context ctx{};
    lambo_lap_record(nullptr, &ctx);
    return int(std::int64_t(ctx.r2));
}
bool lap(int player, int ticks) {
    recomp_context ctx{};
    ctx.r4 = gpr(player);
    ctx.r5 = gpr(ticks);
    lambo_lap_done(nullptr, &ctx);
    return ctx.r2 != 0;
}

// The imported names of a full catalogue: 58 courses, some of them reverse versions.
std::vector<std::string> catalogue() {
    std::vector<std::string> titles;
    for (int i = 0; i < 29; ++i) for (const char* suffix : {" A", " A R"}) titles.push_back("COURSE " + std::to_string(i) + suffix);
    return titles;
}

void test_keys() {
    std::set<std::string> seen;
    std::vector<std::string> tracks;
    for (int circuit = 0; circuit < 6; ++circuit) tracks.push_back(course::track_of(circuit, {}));
    for (const auto& title : catalogue()) tracks.push_back(course::track_of(0, title));
    check(tracks.size() == 64, "six circuits and 58 imported courses");
    records::Book book;
    int ticks = 1000, count = 0;
    for (const auto& track : tracks)
        for (bool reversed : {false, true}) for (bool mirrored : {false, true}) for (int rate : {30, 60, 120}) {
            const course::Key key{track, reversed, mirrored, rate};
            check(seen.insert(course::text(key)).second, "two courses share " + course::text(key));
            check(course::has_own_slot(key) == (track.starts_with("circuit-") && !mirrored && rate == 30), "the save's slots: " + course::text(key));
            check(book.add_lap(key, {++ticks, "ADAM", "DIABLO"}) == 0, "the first lap is a record");
            ++count;
        }
    check(count == 768, "every combination");
    records::Book again;
    check(again.read(book.write()), "a book can be read again");
    ticks = 1000;
    for (const auto& track : tracks)
        for (bool reversed : {false, true}) for (bool mirrored : {false, true}) for (int rate : {30, 60, 120})
            check(again.laps({track, reversed, mirrored, rate}) == std::vector<records::Entry>{{++ticks, "ADAM", "DIABLO"}}, "each course keeps its own record");
    check(course::title({"circuit-2", true, true, 30}) == "Circuit 2, reverse, mirrored", "the name for the player");
}

void test_book() {
    records::Book book;
    const course::Key key{"circuit-3", false, false, 30};
    for (int ticks : {500, 400, 450, 600, 550}) check(book.add_lap(key, {ticks, "A", ""}) >= 0, "five places");
    check(book.add_lap(key, {450, "B", ""}) == 2, "an equal time goes behind the first one");
    check(book.add_lap(key, {600, "C", ""}) == -1, "the sixth time is left out");
    const auto laps = book.laps(key);
    check(laps.size() == 5 && laps[0].ticks == 400 && laps[1].driver == "A" && laps[2].driver == "B" && laps[4].ticks == 550, "in order");
    for (int ticks : {0, -5, 24 * 3600 * 60 + 1}) check(book.add_lap(key, {ticks, "X", ""}) == -1, "a time that cannot be");
    check(book.add_race(key, 3, {9000, "A", ""}) == 0 && book.races(key, 3).size() == 1 && book.races(key, 5).empty(), "races count by their laps");
    for (const char* bad : {"", "nonsense", "[]", "{}", "{\"version\":2}", "{\"version\":1", "{\"version\":\"1\"}"})
        check(!book.read(bad) && book.laps(key).empty(), std::string("not a book: ") + bad);
    check(book.read(R"({"version":1,"laps":{"circuit-3":[{"ticks":"1"},5,{"ticks":-3},{"ticks":70,"driver":7},{"ticks":1e300}],"x":3},"races":[]})") &&
          book.laps(key) == std::vector<records::Entry>{{70, "", ""}}, "entries without sense are left out");
}

void test_file() {
    const auto path = folder / "deep" / "book.json";
    check(records::save_text(path, "one").empty() && read(path) == "one", "a new folder and file");
    check(records::save_text(path, "two").empty() && read(path) == "two", "the file is replaced");
    check(!std::filesystem::exists(folder / "deep" / "book.json.tmp"), "nothing is left over");
    // The place of the file is taken by a folder: the write fails and harms nothing.
    std::filesystem::create_directories(folder / "taken.json" / "inside");
    check(!records::save_text(folder / "taken.json", "three").empty() && std::filesystem::exists(folder / "taken.json" / "inside"), "a failure is told");
}

race::Snapshot a_race(int cars) {
    race::Snapshot race;
    race.valid = true;
    race.race = race_now.race + 1;
    race.mode = race::SingleRace;
    race.phase = race::Racing;
    race.field = cars;
    race.laps = 3;
    for (int i = 0; i < cars; ++i) {
        auto& car = race.cars[std::size_t(i)];
        car.present = true;
        car.channel = i ? i + 4 : 1;
        car.rank = i + 1;
    }
    race.player[0].car = 0;
    race.player[0].name = "ADAM";
    return race;
}

void test_game() {
    records::forget();
    check(record_asked() == -1, "the save keeps the game's own records");
    course_now.mirrored = true;
    check(record_asked() == 99 * 3600 + 59 * 60 + 59, "nothing to beat yet");
    race_now = a_race(6);
    lap(0, 3000);
    check(record_asked() == 3000, "the lap to beat");
    course_now.physics_rate = 60;
    check(record_asked() == 99 * 3600 + 59 * 60 + 59, "another physics rate is another record");
    course_now.physics_rate = 30;
    check(record_asked() == 3000, "the first course again");
    course_now.tick_rate = 60;
    check(record_asked() == 99 * 3600 + 59 * 60 + 59, "and so is another game rate");
    course_now = {"circuit-1", false, false, 30};
    lap(0, 2900);
    check(record_asked() == -1 && records::book().laps(course_now).size() == 1, "the book has the game's own circuits too");
    check(lap(0, 2950), "a lap of the race's own rate can beat the game's record");
    const auto kept = records::book().laps(course_now);
    one_rate = false;
    check(!lap(0, 10) && !ghost_course && records::book().laps(course_now) == kept, "a lap at two rates counts nowhere");
    one_rate = true;
    lap_course = course_now;
    lap_course->physics_rate = lap_course->tick_rate = 120;
    check(!lap(0, 20) && ghost_course == lap_course && records::book().laps(*lap_course).front().ticks == 20 && records::book().laps(course_now) == kept,
          "a whole lap at another rate than the race began with has its own record");
    lap_course.reset();
    freeze = true;
    lap(0, 10);
    freeze = false;
    lap(7, 10);
    lap(-1, 10);
    check(records::book().laps(course_now).front().ticks == 2900, "a stopped clock sets no record");
    records::forget();
    check(records::book().laps(course_now).front() == records::Entry{2900, "ADAM", "LAMBORGHINI DIABLO"}, "the book is read again");

    { std::ofstream(folder / "records.json") << "broken"; }
    records::forget();
    check(records::book().laps(course_now).empty() && read(folder / "records.json.bad") == "broken", "a broken book is kept aside");
    lap(0, 2800);
    records::forget();
    check(records::book().laps(course_now).front().ticks == 2800, "and a new one is written");
}

championship::Plan plan_of(int rounds, int cars) {
    championship::Plan plan = championship::first_plan();
    plan.rounds.resize(std::size_t(rounds), plan.rounds.front());
    plan.cars = cars;
    return plan;
}

void test_points() {
    using namespace championship;
    check(points_for(1) == 25 && points_for(2) == 18 && points_for(10) == 1 && points_for(11) == 0 && points_for(0) == 0, "points");
    for (int cars = 2; cars <= 16; ++cars) {
        Season season(plan_of(3, cars));
        std::vector<int> order(static_cast<std::size_t>(cars));
        std::iota(order.begin(), order.end(), 0);
        check(season.add_result(order) && season.add_result(order) && !season.finished(), "two rounds");
        std::ranges::reverse(order);
        check(season.add_result(order) && season.finished() && !season.add_result(order), "three rounds");
        const auto table = season.standings();
        int total = 0, expected = 0;
        for (const auto& one : table) total += one.points;
        for (int place = 1; place <= cars; ++place) expected += 3 * points_for(place);
        check(int(table.size()) == cars && total == expected && table.front().entrant == 0, "points of " + std::to_string(cars) + " cars");
        check(std::ranges::is_sorted(table, std::ranges::greater{}, &Standing::points), "the table is in order");
    }
    // 25 + 0 against 15 + 10: as many points, but one of them has won.
    Season wins(plan_of(3, 11));
    check(wins.add_result({1, 2, 0, 3, 4, 5, 6, 7, 8, 9, 10}) && wins.add_result({5, 6, 7, 8, 0, 2, 3, 4, 9, 10, 1}), "two rounds of eleven");
    const auto table = wins.standings();
    const auto at = [&](int entrant) { return std::ranges::find(table, entrant, &Standing::entrant) - table.begin(); };
    check(table[std::size_t(at(0))].points == 25 && table[std::size_t(at(1))].points == 25 && at(1) < at(0), "a win decides between equal points");
    // Two cars that won one round each: the last round decides.
    Season last(plan_of(3, 2));
    check(last.add_result({0, 1}) && last.add_result({1, 0}) && last.standings().front().entrant == 1 && last.standings().front().gained == 25, "the last round decides");
    for (const std::vector<int>& bad : {std::vector<int>{0}, {0, 0}, {0, 2}, {0, 1, 2}}) check(!last.add_result(bad), "a result that cannot be");
}

void test_season_file() {
    using namespace championship;
    Season season(plan_of(12, 3));
    season.add_result({2, 0, 1});
    const auto again = Season::read(season.write());
    check(again && *again == season && again->round() == 1 && again->started(), "a season can be read again");
    std::string text = season.write();
    const auto with = [&](const std::string& from, const std::string& to) {
        std::string changed = text;
        changed.replace(changed.find(from), from.size(), to);
        return changed;
    };
    for (const std::string& bad : {std::string(), std::string("{}"), with("\"version\": 1", "\"version\": 9"), with("\"cars\": 3", "\"cars\": 4"),
                                   with("\"cars\": 3", "\"cars\": 99"), with("\"rounds\"", "\"round\""), with("\"laps\": 3", "\"laps\": \"x\"")})
        check(!Season::read(bad), "not a season");
}

void test_builder() {
    using namespace championship;
    Choices now{catalogue(), {"Dry", "Sunset", "Night"}, 0, true, false};
    Builder builder;
    builder.settle(now);
    check(builder.value(Row::Rounds, now) == "6" && builder.value(Row::Circuit, now) == "CIRCUIT 1", "the six circuits");
    for (int i = 0; i < 20; ++i) builder.step(Row::Rounds, 1, now);
    check(builder.plan().rounds.size() == 12 && builder.plan().rounds[6].track == "wdc-COURSE 0 A", "twelve rounds at most, on new courses");
    for (int i = 0; i < 20; ++i) builder.step(Row::Rounds, -1, now);
    check(builder.plan().rounds.size() == 3 && builder.round() == 0, "three at least");
    builder.step(Row::Round, -1, now);
    check(builder.value(Row::Round, now) == "3 OF 3", "the last round");
    builder.step(Row::Direction, 1, now);
    check(builder.plan().rounds[2].reversed && !builder.plan().rounds[0].reversed, "a round has its own direction");
    builder.step(Row::Direction, 1, now);
    check(builder.value(Row::Direction, now) == "MIRRORED", "mirrored");
    builder.step(Row::Direction, 1, now);
    check(round_text(builder.plan().rounds[2]) == "CIRCUIT 3, REVERSE, MIRRORED", "both");
    builder.step(Row::Circuit, -4, now);
    check(builder.plan().rounds[2].track.starts_with("wdc-") && !builder.plan().rounds[2].reversed && builder.plan().rounds[2].mirrored, "an imported course has one direction");
    builder.step(Row::Direction, 1, now);
    check(builder.value(Row::Direction, now) == "NORMAL", "but a mirror picture");
    builder.step(Row::Laps, -3, now);
    check(builder.plan().rounds[2].laps == 30, "laps go around");
    builder.step(Row::Weather, 1, now);
    check(builder.value(Row::Weather, now) == "SUNSET", "weather");
    builder.step(Row::Car, 1, now);
    check(quick_race::car_open(builder.plan().car, 0, false) && builder.plan().car != 0, "locked cars are passed over");

    const auto request = race_of(builder.plan(), 2, now);
    check(request.course > 0 && request.launch[LAUNCH_CIRCUIT] == 0 && request.launch[LAUNCH_LAPS] == 30 && request.weather == 1 && !request.mirrored &&
          request.cars == builder.plan().cars && request.launch[LAUNCH_MODE] == 2, "the race of a round");
    Plan plan = builder.plan();
    plan.rounds[0].weather = "Snow";
    plan.cars = 50;
    settle(plan, {}, now.weathers);
    check(plan.rounds[2].track == "circuit-1" && plan.rounds[0].weather == "Dry" && plan.cars == 16, "what is gone gives way");
}

void test_season() {
    using namespace championship;
    forget();
    Plan plan = plan_of(3, 4);
    plan.rounds[1] = {"circuit-2", true, false, 2, "Dry"};
    plan.rounds[1].weather = "Night";
    std::vector<std::uint8_t> memory(0x800000);
    std::uint8_t* rdram = memory.data();
    const auto tick = [&](int state, int screen = 1) {
        MEM_H(0, static_cast<gpr>(static_cast<std::int32_t>(0x80098560u))) = std::int16_t(screen);
        MEM_H(0, static_cast<gpr>(static_cast<std::int32_t>(LAMBO_GUEST_GAME_STATE_ADDR))) = std::int16_t(state);
        lambo_records_tick(rdram);
    };
    weather_now = 2, mirrored_now = 1, cars_now = 7;
    check(!start_round(), "no season, no race");
    begin(plan);
    bool heard = false;         // whether the page would open
    int menus = 10;
    const auto drive = [&](course::Key key, std::vector<int> places, bool finished, int last_phase, bool round = true) {
        const int before = starts;
        if (round) check(start_round() && starts == before + 1 && started.championship && cars_now == 4, "the round asks for its race");
        race_launched(round);
        course_now = std::move(key);
        race_now = a_race(4);
        tick(8);
        for (std::size_t i = 0; i < places.size(); ++i) race_now.cars[i].place = places[i];
        race_now.phase = last_phase;
        if (finished) race_now.cars[0].status = race::FinishedRace, race_now.player[0].race_ticks = 7000;
        tick(8);
        race_now.valid = false;
        tick(9);
        for (int screen : {25, 27, 21, 7}) tick(10, screen); // results, statistics, a name, records
        check(!take_finished_round(), "the game shows its results first");
        tick(menus, 1);         // its first menu, which can still belong to the state of the results
        heard = take_finished_round();
        if (round) check(weather_now == 2 && mirrored_now == 1 && cars_now == 7, "the player's own settings come back");
    };
    drive({"circuit-1", false, false, 30}, {2, 1, -1, -1}, true, race::Finished);
    check(heard && !take_finished_round(), "the page hears of a round once");
    const auto races = records::book().races({"circuit-1", false, false, 30}, 3);
    check(season().round() == 1 && season().standings().front().entrant == 1 && season().standings()[1].points == 18, "the first round");
    check(records::book().races({"circuit-1", false, false, 30}, 3).size() == 1, "the race has a record");

    menus = 6;                  // after a race that is left
    drive({"circuit-2", true, false, 30}, {}, false, race::Leaving);
    check(season().round() == 1 && !heard, "a race that the player leaves does not count");
    drive({"circuit-2", false, false, 30}, {1, 2, 3, 4}, true, race::Finished);
    check(season().round() == 1, "a race on another course does not count");
    drive({"circuit-2", true, false, 30}, {1, 2, 3, 4}, true, race::Finished, false);
    check(season().round() == 1, "a quick race does not count, even on the same course");
    one_rate = false;
    drive({"circuit-1", false, false, 30}, {1, 2, 3, 4}, true, race::Finished, false);
    one_rate = true;
    check(races.size() == 1 && records::book().races({"circuit-1", false, false, 30}, 3) == races, "a race at two rates has no record");
    // A restart: the first attempt is dropped and the second counts.
    check(start_round() && started.weather == 2 && started.launch[LAUNCH_REVERSED] == 1 && started.launch[LAUNCH_LAPS] == 2, "the race of round two");
    race_launched(true);
    course_now = {"circuit-2", true, false, 30};
    race_now = a_race(4);
    tick(8);
    race_now = a_race(4);
    tick(8);
    race_now.valid = false;
    tick(6);
    check(season().round() == 1, "a restarted race that is left does not count either");
    forget();
    check(season().round() == 1 && season().plan() == plan, "the season goes on after a restart");
    drive({"circuit-2", true, false, 30}, {1, 2, 3, 4}, true, race::Finished);
    drive({"circuit-3", false, false, 30}, {1, 2, 3, 4}, true, race::Finished);
    check(!start_round(), "no race after the last round");
    check(season().finish(1, 0) == 1 && season().finish(0, 0) == 2 && season().finish(3, 0) == 0, "the place in each round");
    check(season().finished() && season().standings().front().entrant == 0 && season().standings().front().points == 68, "the season is over");
    check(records::book().races({"circuit-2", true, false, 30}, 3).size() == 2 && records::book().races({"circuit-2", false, false, 30}, 3).size() == 1, "each direction has its own");
}
} // namespace

int main() {
    folder = std::filesystem::temp_directory_path() / ("lambo-records-" + std::to_string(std::filesystem::file_time_type::clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(folder);
    test_keys();
    test_book();
    test_file();
    test_game();
    test_points();
    test_season_file();
    test_builder();
    test_season();
    std::filesystem::remove_all(folder);
    if (failures) return 1;
    std::puts("records and championship passed");
    return 0;
}
