// The quick race page's choices, what it asks of the game, and what happens to a choice
// that is still locked when the race starts. No cartridge is needed.
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>

#include "lambo_car_card.h"
#include "lambo_cheats.h"
#include "lambo_config.h"
#include "lambo_quick_race.h"
#include "lambo_vehicle.h"
#include "lambo_wdc_track.h"
#include "recomp.h"

using namespace lambo::quick_race;

namespace {
bool all_cars = false;
int weather = 0, mirrored = 0, race_cars = 6;
std::vector<std::string> courses;
std::vector<int> launched;
int launched_course = -1, launches = 0;
int failures = 0;
void check(bool condition, const std::string& message) {
    if (!condition) { std::fprintf(stderr, "FAIL %s\n", message.c_str()); ++failures; }
}
constexpr const char* kWeather[]{"Dry", "Sunset", "Night", "Wet", "Wet night", "Dynamic"};
}
namespace lambo::cheats { bool enabled(Cheat cheat) { return cheat == Cheat::ExtraVehicles && all_cars; } }
namespace lambo::config {
int choice(Choice which) { return which == Choice::Mirrored ? mirrored : weather; }
void set_choice(Choice which, int value) { (which == Choice::Mirrored ? mirrored : weather) = value; }
std::span<const char* const> choice_names(Choice) { return kWeather; }
int race_cars() { return ::race_cars; }
void set_race_cars(int count) { ::race_cars = count; }
bool car_select_info() { return false; }
}
int rounds = 0;
namespace lambo::championship { void race_launched(bool round) { rounds += round; } }
namespace lambo::wdc { std::vector<std::string> course_titles() { return courses; } }
extern "C" void lambo_warp_race(const int* options, int course) {
    launched.assign(options, options + LAUNCH_OPTION_COUNT);
    launched_course = course;
    ++launches;
}

int main() {
    std::vector<uint8_t> memory(0x800000);
    uint8_t* rdram = memory.data();
    const auto frame = [&](int state, unsigned progress) {
        MEM_H(0, static_cast<gpr>(static_cast<int32_t>(LAMBO_GUEST_GAME_STATE_ADDR))) = int16_t(state);
        MEM_H(0, static_cast<gpr>(static_cast<int32_t>(0x800A4170u))) = int16_t(progress);
        tick(rdram);
    };

    // The page opens with the player's own settings.
    weather = 2;
    race_cars = 12;
    Limits now = limits();
    check(!now.known, "nothing is known before the game reads the save");
    Setup setup;
    check(setup.value(Row::Mode, now) == "SINGLE RACE" && setup.value(Row::Circuit, now) == "CIRCUIT 1" &&
          setup.value(Row::Laps, now) == "3" && setup.value(Row::Weather, now) == "NIGHT" && setup.value(Row::Cars, now) == "12" &&
          setup.value(Row::Level, now) == "NOVICE" && setup.value(Row::Car, now) == "LAMBORGHINI DIABLO" &&
          setup.value(Row::Paint, now) == "1 OF 3" && setup.value(Row::Gearbox, now) == "AUTOMATIC" &&
          setup.value(Row::Direction, now) == "NORMAL", "the page opens with a race that can be started at once");
    Request request = setup.request();
    check(request.launch == std::array<int, LAUNCH_OPTION_COUNT>{1, 0, 3, 0, 2, 0, 0, 0} && request.course == 0 &&
          request.weather == 2 && request.cars == 12, "the first race");

    // Every row goes round, both ways.
    for (int i = 0; i < kRows; ++i) {
        const Row row = Row(i);
        std::set<std::string> seen;
        const std::string first = setup.value(row, now);
        int steps = 0;
        do { seen.insert(setup.value(row, now)); setup.step(row, 1, now); } while (setup.value(row, now) != first && ++steps < 100);
        check(steps + 1 == int(seen.size()) && seen.size() > 1, std::string("a full round of ") + title(row));
        setup.step(row, -1, now);
        setup.step(row, 1, now);
        check(setup.value(row, now) == first, std::string("back and forth in ") + title(row));
    }

    // All the parts of a request.
    for (int i = 0; i < 4; ++i) setup.step(Row::Circuit, 1, now);
    setup.step(Row::Direction, 1, now);
    setup.step(Row::Laps, 1, now);
    setup.step(Row::Weather, 1, now);
    setup.step(Row::Cars, -1, now);
    setup.step(Row::Level, 1, now);
    setup.step(Row::Car, -1, now);
    setup.step(Row::Paint, -1, now);
    setup.step(Row::Gearbox, 1, now);
    request = setup.request();
    check(request.launch == std::array<int, LAUNCH_OPTION_COUNT>{1, 4, 4, 23, 2, 1, 1, 1} && request.weather == 3 && request.cars == 11 && !request.mirrored, "each choice reaches the request");
    check(setup.category() == 7 && setup.level() == 1, "the car card shows the chosen car");

    // The other kinds of race leave out what they do not use.
    setup.step(Row::Mode, 1, now);
    check(setup.value(Row::Mode, now) == "TIME TRIAL" && !setup.enabled(Row::Laps, now) && !setup.enabled(Row::Cars, now) &&
          setup.enabled(Row::Circuit, now), "a time trial has no laps and no other cars");
    check(setup.request().launch[LAUNCH_MODE] == 0 && setup.request().cars == 0, "a time trial leaves the number of cars alone");
    const std::string laps = setup.value(Row::Laps, now);
    setup.step(Row::Laps, 1, now);
    check(setup.value(Row::Laps, now) == laps && setup.request().launch[LAUNCH_LAPS] == 4, "a row that is off does not move");
    setup.step(Row::Mode, 1, now);
    check(setup.value(Row::Mode, now) == "CHAMPIONSHIP" && !setup.enabled(Row::Circuit, now) && !setup.enabled(Row::Direction, now) &&
          !setup.enabled(Row::Laps, now) && setup.enabled(Row::Cars, now), "a championship brings its own circuits");
    check(setup.request().launch[LAUNCH_MODE] == 3 && setup.request().launch[LAUNCH_REVERSED] == LAUNCH_KEEP, "a championship keeps its rounds");
    setup.step(Row::Mode, 1, now);

    // World Driver Championship circuits.
    courses = {"Zurich A", "New Zealand"};
    now = limits();
    setup.step(Row::Circuit, 1, now);   // from 5 to 6
    setup.step(Row::Circuit, 1, now);
    check(setup.value(Row::Circuit, now) == "ZURICH A" && setup.value(Row::Direction, now) == "NORMAL", "an imported circuit runs one way");
    setup.step(Row::Direction, 1, now);
    check(setup.value(Row::Direction, now) == "MIRRORED" && setup.request().mirrored && setup.request().launch[LAUNCH_REVERSED] == 0, "but it can be mirrored");
    setup.step(Row::Circuit, 1, now);
    request = setup.request();
    check(request.course == 2 && request.launch[LAUNCH_CIRCUIT] == 0 && request.launch[LAUNCH_REVERSED] == 0, "an imported circuit takes the place of circuit 1");
    courses.clear();
    now = limits();
    setup.settle(now);
    check(setup.value(Row::Circuit, now) == "CIRCUIT 1" && setup.request().course == 0, "a circuit that is gone gives way");

    // A request waits for the game, and starts once.
    start(request);
    check(weather == request.weather && mirrored == 1 && race_cars == request.cars, "the weather and the number of cars are the player's settings");
    for (int state : {0, 1, 2, 7}) frame(state, 0xff);
    check(launches == 0, "the race waits while the game starts or loads");
    frame(4, 0xff);
    check(launches == 1 && launched_course == 2 && std::equal(launched.begin(), launched.end(), request.launch.begin()), "the race starts with every choice");
    frame(4, 0xff);
    check(launches == 1 && rounds == 0, "a race starts once");
    check(take_notice().empty(), "nothing was locked");
    start(request);
    frame(10, 0xff);
    check(launches == 2, "a race also starts from the results and the menus after them");
    launches = 1;

    // What is locked: guest/menu_setup.c.
    check(limits().known && limits().progress == 0xff, "the page knows what has been won");
    for (int category = 0; category < 8; ++category) {
        check(car_open(category, 0, false) == (category == 0 || category == 4), "two cars are always open");
        check(car_open(category, 0, true) && car_open(category, 0x3f, false), "all cars open");
    }
    Setup fresh;
    frame(4, 0);
    request = fresh.request();
    request.launch[LAUNCH_MODEL] = 23;
    request.launch[LAUNCH_REVERSED] = 1;
    start(request);
    frame(4, 0);
    check(launched[LAUNCH_MODEL] == 2 && launched[LAUNCH_REVERSED] == 1, "a locked choice gives way when the race starts");
    const std::string notice = take_notice();
    check(notice == "The FERRARI TESTAROSSA is still locked. You drive the LAMBORGHINI DIABLO.", notice);
    check(take_notice().empty(), "the player is told once");
    all_cars = true;
    start(request);
    frame(4, 0);
    check(launched[LAUNCH_MODEL] == 23 && launched[LAUNCH_REVERSED] == 1 && take_notice().empty(), "the cheat opens everything");
    all_cars = false;

    // Once the save is known, the page itself offers only what is open.
    now = limits();
    std::set<std::string> offered;
    for (int i = 0; i < 8; ++i) { offered.insert(fresh.value(Row::Car, now)); fresh.step(Row::Car, 1, now); }
    check(offered == std::set<std::string>{"LAMBORGHINI DIABLO", "LAMBORGHINI COUNTACH"}, "locked cars are passed over");
    check(fresh.enabled(Row::Direction, now), "both directions are open to all");
    setup.step(Row::Car, -1, now);
    setup.settle(now);
    check(car_open(setup.category(), 0, false), "a locked car gives way when the page opens");

    if (!failures) std::puts("PASS quick race");
    return failures != 0;
}
