// The season of this player: its file, and the rounds that the game has finished.
#include "lambo_championship.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <mutex>
#include <optional>
#include <utility>

#include "lambo_cheats.h"
#include "lambo_config.h"
#include "lambo_course.h"
#include "lambo_log.h"
#include "lambo_race_snapshot.h"
#include "lambo_records.h"

namespace lambo::championship {
namespace {
std::mutex mutex;
Season current;                 // under the mutex, like the rest
bool loaded = false;
bool launched = false, racing = false; // the next race is the round, the running one is
bool counted = false, round_done = false;
// What the rounds change is the player's again afterwards.
struct Settings { int weather, mirrored, cars; };
std::optional<Settings> own;

std::filesystem::path path() { return lambo::config::app_config_dir() / "championship.json"; }

Season& open() {
    if (!std::exchange(loaded, true)) {
        std::ifstream file(path(), std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(file), {}};
        if (const auto saved = Season::read(text)) current = *saved;
        else if (!text.empty()) LAMBO_LOG_WARN("championship", "championship.json cannot be read; a new season starts\n");
    }
    return current;
}

void save() {
    if (const std::string problem = records::save_text(path(), current.write()); !problem.empty())
        LAMBO_LOG_WARN("championship", "%s\n", problem.c_str());
}

// Test runs: the file of a season whose rounds follow each other without the page.
const char* planned() { static const char* text = std::getenv("LAMBO_CHAMPIONSHIP"); return text && *text ? text : nullptr; }
} // namespace

Choices choices() {
    const quick_race::Limits limits = quick_race::limits();
    Choices now{limits.courses, {}, limits.progress, limits.known, limits.all_cars};
    for (const char* name : lambo::config::choice_names(lambo::config::Choice::Weather)) now.weathers.emplace_back(name);
    return now;
}

Season season() {
    std::lock_guard lock(mutex);
    return open();
}

void begin(const Plan& plan) {
    std::lock_guard lock(mutex);
    open() = Season(plan);
    launched = racing = counted = round_done = false;
    save();
}

bool start_round() {
    using lambo::config::Choice;
    const Choices now = choices();
    quick_race::Request request;
    {
        std::lock_guard lock(mutex);
        Season& season = open();
        if (season.plan().rounds.empty() || season.finished()) return false;
        request = race_of(season.plan(), season.round(), now);
        if (!own) own = Settings{lambo::config::choice(Choice::Weather), lambo::config::choice(Choice::Mirrored), lambo::config::race_cars()};
    }
    quick_race::start(request);
    return true;
}

void race_launched(bool round) {
    std::lock_guard lock(mutex);
    launched = round;
    // Another race has settings of its own now.
    if (!round) own.reset();
}

void begin_planned() {
    static bool begun = false;
    if (!planned() || std::exchange(begun, true)) return;
    {
        std::ifstream file(planned(), std::ios::binary);
        const auto season = Season::read({std::istreambuf_iterator<char>(file), {}});
        if (!season) { LAMBO_LOG_WARN("championship", "LAMBO_CHAMPIONSHIP names no season: %s\n", planned()); return; }
        std::lock_guard lock(mutex);
        open() = *season;
        save();
    }
    start_round();
}

void menus_reached() {
    std::optional<Settings> restore;
    bool go_on = false;
    {
        std::lock_guard lock(mutex);
        launched = racing = false;
        if (std::exchange(counted, false)) round_done = true;
        if (planned()) go_on = std::exchange(round_done, false);
        restore = std::exchange(own, {});
    }
    if (restore) {
        lambo::config::set_choice(lambo::config::Choice::Weather, restore->weather);
        lambo::config::set_choice(lambo::config::Choice::Mirrored, restore->mirrored);
        lambo::config::set_race_cars(restore->cars);
    }
    if (go_on) start_round();
}

bool take_finished_round() {
    std::lock_guard lock(mutex);
    return std::exchange(round_done, false);
}

void forget() {
    std::lock_guard lock(mutex);
    current = {};
    loaded = launched = racing = counted = round_done = false;
    own.reset();
}

} // namespace lambo::championship

// The game thread, when a race begins. A restart begins the same round again.
void lambo_championship_race_begun() {
    using namespace lambo::championship;
    std::lock_guard lock(mutex);
    racing = launched;
}

// The game thread, when a race ends. One that the player leaves or restarts does not count,
// and the same round is still to come.
void lambo_championship_race_left(const lambo::race::Snapshot& race, const lambo::course::Key& key, bool over) {
    using namespace lambo::championship;
    std::lock_guard lock(mutex);
    if (!std::exchange(racing, false) || !over || open().finished() || current.plan().rounds.empty()) return;
    const Round& round = current.plan().rounds[std::size_t(current.round())];
    if (race.mode != lambo::race::SingleRace || race.players != 1 || race.field != current.plan().cars || round.track != key.track ||
        round.reversed != key.reversed || round.mirrored != key.mirrored) {
        LAMBO_LOG_WARN("championship", "the race that ended was not round %d\n", current.round() + 1);
        return;
    }
    std::vector<int> order;
    for (int car = 0; car < race.field; ++car) order.push_back(car);
    // Cars that have not finished keep their place on the road, behind those that have.
    const auto place = [&](int car) {
        const auto& one = race.cars[std::size_t(car)];
        return one.place > 0 ? one.place : 100 + one.rank;
    };
    std::ranges::stable_sort(order, {}, place);
    if (!current.add_result(order)) return;
    launched = false;
    counted = true;
    save();
    const auto table = current.standings();
    const auto player = std::ranges::find(table, 0, &Standing::entrant);
    LAMBO_LOG_INFO("championship", "round=%d of %d course=%s finished=%d points=%d standing=%d leader=%d\n", current.round(),
        int(current.plan().rounds.size()), lambo::course::text(key).c_str(), int(std::ranges::find(order, 0) - order.begin()) + 1,
        player->points, player->place, table.front().entrant);
}
