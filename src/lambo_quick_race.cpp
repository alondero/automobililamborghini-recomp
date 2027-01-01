#include "lambo_quick_race.h"

#include <algorithm>
#include <mutex>
#include <optional>
#include <utility>

#include "lambo_car_card.h"
#include "lambo_championship.h"
#include "lambo_cheats.h"
#include "lambo_config.h"
#include "lambo_log.h"
#include "lambo_vehicle.h"
#include "lambo_wdc_track.h"
#include "recomp.h"

extern "C" void lambo_warp_race(const int* options, int course);

namespace lambo::quick_race {
namespace {

constexpr int kSingle = 0, kTimeTrial = 1, kChampionship = 2;
constexpr std::array kModes{2, 0, 3}; // the game's race modes
constexpr int kReversed = 1, kMirrored = 2; // added up in the Direction row
constexpr int kCircuits = 6, kMostLaps = 30, kPaints = 3, kFewestCars = 2, kMostCars = 16;
// The game lists its 24 models by car, three paints each. tests/test_car_card_rom.py.
constexpr std::array kCars{0, 4, 1, 2, 3, 5, 6, 7};
// guest/menu_setup.c opens a car with one of these bits. Zero is always open.
constexpr std::array<unsigned, 8> kCarBits{0, 0x04, 0x08, 0x02, 0, 0x01, 0x20, 0x10};
// Fragile bridge: the game's halfword of what has been won, saved_progress in
// guest/guest_globals.h. Read on the game thread only.
constexpr std::uint32_t kProgress = 0x800A4170u;

std::mutex mutex;
std::optional<Request> waiting;         // under the mutex, like the three below
std::string notice;
bool known = false;
unsigned progress_now = 0;

std::string upper(std::string text) {
    for (char& c : text) if (c >= 'a' && c <= 'z') c = char(c - 32);
    return text;
}
std::string name_of(int category) { return lambo::car_card::stats_for_category(category)->name; }
} // namespace

const char* title(Row row) {
    constexpr std::array names{"RACE", "CIRCUIT", "DIRECTION", "LAPS", "WEATHER", "CARS", "LEVEL", "CAR", "PAINT", "GEARBOX"};
    static_assert(names.size() == std::size_t(kRows));
    return names[std::size_t(row)];
}

int model_of(int category, int paint) {
    return int(std::ranges::find(kCars, category) - kCars.begin()) * kPaints + paint;
}

bool car_open(int category, unsigned progress, bool all_cars) {
    const unsigned bit = kCarBits[std::size_t(category)];
    return all_cars || bit == 0 || (progress & bit) != 0;
}

Limits limits() {
    Limits now;
    now.all_cars = lambo::cheats::enabled(lambo::cheats::Cheat::ExtraVehicles);
    now.courses = lambo::wdc::course_titles();
    std::lock_guard lock(mutex);
    now.known = known;
    now.progress = progress_now;
    return now;
}

Setup::Setup() {
    at(Row::Laps) = 3 - 1;
    at(Row::Weather) = lambo::config::choice(lambo::config::Choice::Weather);
    at(Row::Direction) = lambo::config::choice(lambo::config::Choice::Mirrored) ? kMirrored : 0;
    at(Row::Cars) = std::clamp(lambo::config::race_cars(), kFewestCars, kMostCars) - kFewestCars;
}

int Setup::count(Row row, const Limits& now) const {
    switch (row) {
    case Row::Mode: return int(kModes.size());
    case Row::Circuit: return kCircuits + int(now.courses.size());
    case Row::Laps: return kMostLaps;
    case Row::Weather: return int(lambo::config::choice_names(lambo::config::Choice::Weather).size());
    case Row::Cars: return kMostCars - kFewestCars + 1;
    case Row::Car: return int(kCars.size());
    case Row::Paint: return kPaints;
    case Row::Direction: return 4;
    default: return 2;
    }
}

bool Setup::enabled(Row row, const Limits& now) const {
    const int mode = at(Row::Mode);
    switch (row) {
    case Row::Circuit: return mode != kChampionship;
    case Row::Direction: return mode != kChampionship;
    case Row::Laps: return mode == kSingle;
    case Row::Cars: return mode != kTimeTrial;
    default: return true;
    }
}

void Setup::step(Row row, int direction, const Limits& now) {
    if (!enabled(row, now)) return;
    const int all = count(row, now);
    // An imported course has one direction of its own.
    if (row == Row::Direction && at(Row::Circuit) >= kCircuits) {
        at(row) ^= kMirrored;
        return;
    }
    do at(row) = (at(row) + direction + all) % all;
    while (row == Row::Car && now.known && !car_open(category(), now.progress, now.all_cars)); // two are always open
    if (at(Row::Circuit) >= kCircuits) at(Row::Direction) &= kMirrored;
}

void Setup::settle(const Limits& now) {
    if (at(Row::Circuit) >= count(Row::Circuit, now)) at(Row::Circuit) = 0;
    if (now.known && !car_open(category(), now.progress, now.all_cars)) at(Row::Car) = 0;
}

int Setup::category() const { return kCars[std::size_t(at(Row::Car))]; }

std::string Setup::value(Row row, const Limits& now) const {
    const int here = at(row);
    if (at(Row::Mode) == kChampionship && (row == Row::Circuit || row == Row::Direction || row == Row::Laps)) return "AS SET UP IN THE GAME";
    if (at(Row::Mode) == kTimeTrial && row == Row::Laps) return "NO LIMIT";
    if (at(Row::Mode) == kTimeTrial && row == Row::Cars) return "ONLY YOU";
    switch (row) {
    case Row::Mode: return std::array{"SINGLE RACE", "TIME TRIAL", "CHAMPIONSHIP"}[std::size_t(here)];
    case Row::Circuit:
        if (here < kCircuits) return "CIRCUIT " + std::to_string(here + 1);
        return std::size_t(here - kCircuits) < now.courses.size() ? upper(now.courses[std::size_t(here - kCircuits)]) : "";
    case Row::Direction: return std::array{"NORMAL", "REVERSE", "MIRRORED", "REVERSE, MIRRORED"}[std::size_t(here)];
    case Row::Laps: return std::to_string(here + 1);
    case Row::Weather: return upper(lambo::config::choice_names(lambo::config::Choice::Weather)[std::size_t(here)]);
    case Row::Cars: return std::to_string(here + kFewestCars);
    case Row::Level: return here ? "EXPERT" : "NOVICE";
    case Row::Car: return name_of(category());
    case Row::Paint: return std::to_string(here + 1) + " OF " + std::to_string(kPaints);
    case Row::Gearbox: return here ? "MANUAL" : "AUTOMATIC";
    default: return {};
    }
}

Request Setup::request() const {
    Request result;
    const int circuit = at(Row::Circuit);
    const bool championship = at(Row::Mode) == kChampionship, imported = !championship && circuit >= kCircuits;
    result.course = imported ? circuit - kCircuits + 1 : 0;
    result.launch[LAUNCH_PLAYERS] = 1;
    result.launch[LAUNCH_CIRCUIT] = imported || championship ? 0 : circuit;
    result.launch[LAUNCH_LAPS] = at(Row::Laps) + 1;
    result.launch[LAUNCH_MODEL] = at(Row::Car) * kPaints + at(Row::Paint);
    result.launch[LAUNCH_MODE] = kModes[std::size_t(at(Row::Mode))];
    result.launch[LAUNCH_DIFFICULTY] = at(Row::Level);
    // A championship keeps the direction of each of its rounds.
    result.launch[LAUNCH_REVERSED] = championship ? LAUNCH_KEEP : at(Row::Direction) & kReversed;
    result.mirrored = (at(Row::Direction) & kMirrored) != 0;
    result.launch[LAUNCH_MANUAL] = at(Row::Gearbox);
    result.weather = at(Row::Weather);
    result.cars = at(Row::Mode) == kTimeTrial ? 0 : at(Row::Cars) + kFewestCars;
    return result;
}

void start(const Request& request) {
    lambo::config::set_choice(lambo::config::Choice::Weather, request.weather);
    lambo::config::set_choice(lambo::config::Choice::Mirrored, request.mirrored);
    if (request.cars) lambo::config::set_race_cars(request.cars);
    std::lock_guard lock(mutex);
    waiting = request;
}

void tick(std::uint8_t* rdram) {
    const int state = MEM_H(0, static_cast<gpr>(static_cast<std::int32_t>(LAMBO_GUEST_GAME_STATE_ADDR)));
    // The title screens on, but not while a race loads. The save has been read by then.
    // lambo_warp_tick() decides when the screen that is shown can give way to a race.
    if (state < 3 || state == 7 || state > 16) return;
    const unsigned progress = MEM_HU(0, static_cast<gpr>(static_cast<std::int32_t>(kProgress)));
    std::unique_lock lock(mutex);
    known = true;
    progress_now = progress;
    if (!waiting) return;
    Request request = *waiting;
    waiting.reset();
    int& model = request.launch[LAUNCH_MODEL];
    const int reversed = request.launch[LAUNCH_REVERSED];
    const int category = kCars[std::size_t(model / kPaints)];
    if (!car_open(category, progress, lambo::cheats::enabled(lambo::cheats::Cheat::ExtraVehicles))) {
        model %= kPaints;
        notice = "The " + name_of(category) + " is still locked. You drive the " + name_of(kCars[0]) + ".";
    }
    lock.unlock();
    LAMBO_LOG_INFO("quick-race", "mode=%d circuit=%d course=%d laps=%d model=%d level=%d reversed=%d mirrored=%d manual=%d weather=%d cars=%d\n",
        request.launch[LAUNCH_MODE], request.launch[LAUNCH_CIRCUIT] + 1, request.course, request.launch[LAUNCH_LAPS], model,
        request.launch[LAUNCH_DIFFICULTY], reversed, request.mirrored, request.launch[LAUNCH_MANUAL], request.weather, request.cars);
    lambo::championship::race_launched(request.championship);
    lambo_warp_race(request.launch.data(), request.course);
}

std::string take_notice() {
    std::lock_guard lock(mutex);
    return std::exchange(notice, {});
}

} // namespace lambo::quick_race
