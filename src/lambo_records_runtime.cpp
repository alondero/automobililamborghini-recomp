// The player's book of records: what the game asks and reports on its own thread, and the
// file records.json next to the settings.
#include "lambo_records.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <mutex>
#include <optional>
#include <utility>

#include "lambo_car_card.h"
#include "lambo_championship.h"
#include "lambo_cheats.h"
#include "lambo_config.h"
#include "lambo_guest_calls.h"
#include "lambo_log.h"
#include "lambo_race_field.h"
#include "lambo_race_snapshot.h"
#include "lambo_vehicle.h"

void lambo_ghost_lap_done(int player, int ticks, const std::optional<lambo::course::Key>& course);
void lambo_championship_race_begun();
void lambo_championship_race_left(const lambo::race::Snapshot& race, const lambo::course::Key& key, bool over);

namespace lambo::records {
namespace {

// Fragile bridge: two halfwords of the game, read on the game thread. game_state is one
// of guest/game_constants.h, and menu_screen of guest/guest_globals.h the screen that is
// shown. After the results the menus go on in the state of the results, so there only the
// first menu, for the number of players, tells that the results are done.
constexpr std::uint32_t kMenuScreen = 0x80098560u;
constexpr int kMenus = 6, kRaceResults = 10, kChampionshipResults = 12, kSplitResults = 16, kPlayersScreen = 1;

bool in_menus(std::uint8_t* rdram, int state) {
    if (state == kMenus) return true;
    return (state == kRaceResults || state == kChampionshipResults || state == kSplitResults) &&
        MEM_H(0, static_cast<gpr>(static_cast<std::int32_t>(kMenuScreen))) == kPlayersScreen;
}
constexpr int kNothingToBeat = 99 * 3600 + 59 * 60 + 59; // what the clock can show

std::mutex mutex;
Book the_book;                  // under the mutex
bool loaded = false;

std::filesystem::path path() { return lambo::config::app_config_dir() / "records.json"; }

Book& open() {
    if (loaded) return the_book;
    loaded = true;
    std::ifstream file(path(), std::ios::binary);
    if (!file) return the_book;
    const std::string text{std::istreambuf_iterator<char>(file), {}};
    file.close();               // Windows renames no open file
    if (!the_book.read(text)) {
        // Kept for the player: the next record writes a new file.
        std::error_code ignored;
        std::filesystem::path aside = path();
        aside += ".bad";
        std::filesystem::rename(path(), aside, ignored);
        LAMBO_LOG_WARN("records", "records.json cannot be read and is now records.json.bad\n");
    }
    return the_book;
}

void save() {
    if (const std::string problem = save_text(path(), the_book.write()); !problem.empty())
        LAMBO_LOG_WARN("records", "%s\n", problem.c_str());
}

Entry entry_of(const race::Snapshot& race, int player, int ticks) {
    const auto& driver = race.player[std::size_t(player)];
    const auto* stats = driver.car >= 0 ? car_card::stats_for_category(race.cars[std::size_t(driver.car)].category) : nullptr;
    return {ticks, driver.name, stats ? stats->name : ""};
}

bool cheated() {
    return cheats::enabled(cheats::Cheat::FreezeLapTimers) || cheats::enabled(cheats::Cheat::InfiniteTime);
}

} // namespace

Book book() {
    std::lock_guard lock(mutex);
    return open();
}

void forget() {
    std::lock_guard lock(mutex);
    the_book = {};
    loaded = false;
}

} // namespace lambo::records

using namespace lambo;
using namespace lambo::records;

extern "C" void lambo_lap_record(std::uint8_t* rdram, recomp_context* ctx) {
    const course::Key key = course::now(rdram);
    if (course::has_own_slot(key)) {
        ctx->r2 = static_cast<gpr>(-1);
        return;
    }
    const auto laps = book().laps(key);
    ctx->r2 = laps.empty() ? kNothingToBeat : laps.front().ticks;
}

extern "C" void lambo_lap_done(std::uint8_t* rdram, recomp_context* ctx) {
    const int player = static_cast<std::int32_t>(ctx->r4), ticks = static_cast<std::int32_t>(ctx->r5);
    ctx->r2 = 1;
    if (player < 0 || player >= race::kPlayers) return;
    const std::optional<course::Key> key = course::of_lap(rdram, player);
    course::lap_over(rdram, player);
    ctx->r2 = key == course::now(rdram);
    if (cheated()) return;
    lambo_ghost_lap_done(player, ticks, key);
    if (!key) {
        LAMBO_LOG_INFO("records", "lap player=%d ticks=%d does not count: the rate changed\n", player + 1, ticks);
        return;
    }
    const race::Snapshot race = race::read_snapshot(rdram);
    std::lock_guard lock(mutex);
    const int place = open().add_lap(*key, entry_of(race, player, ticks));
    LAMBO_LOG_INFO("records", "lap player=%d course=%s ticks=%d place=%d\n", player + 1, course::text(*key).c_str(), ticks, place + 1);
    if (place >= 0) save();
}

static void store_races(const race::Snapshot& race, const course::Key& key) {
    if ((race.mode != race::SingleRace && race.mode != race::Championship) || cheated()) return;
    std::lock_guard lock(mutex);
    bool changed = false;
    for (int player = 0; player < race.players; ++player) {
        const auto& driver = race.player[std::size_t(player)];
        if (driver.car < 0 || race.cars[std::size_t(driver.car)].status != race::FinishedRace) continue;
        const int place = open().add_race(key, race.laps, entry_of(race, player, driver.race_ticks));
        LAMBO_LOG_INFO("records", "race player=%d course=%s laps=%d ticks=%d place=%d\n", player + 1, course::text(key).c_str(),
            race.laps, driver.race_ticks, place + 1);
        changed |= place >= 0;
    }
    if (changed) save();
}

// Once per update, after the snapshot of the race. Sees a race end, by itself or because the
// player leaves it, and tells the books.
void lambo_records_tick(std::uint8_t* rdram) {
    static race::Snapshot before;
    static course::Key key;
    static std::optional<course::Key> key_of_times;
    const race::Snapshot now = race::latest();
    if (before.valid && (!now.valid || now.race != before.race)) {
        const bool over = before.phase == race::Finished || before.phase == race::TimeOut;
        if (over && key_of_times) store_races(before, *key_of_times);
        lambo_championship_race_left(before, key, over);
    }
    if (now.valid && (!before.valid || now.race != before.race)) lambo_championship_race_begun();
    if (now.valid) key = course::now(rdram), key_of_times = course::of_race(rdram);
    const int state = MEM_H(0, static_cast<gpr>(static_cast<std::int32_t>(LAMBO_GUEST_GAME_STATE_ADDR)));
    static bool had_menus = false;
    const bool menus = in_menus(rdram, state);
    if (state >= 3 && state < 7) championship::begin_planned();
    if (!std::exchange(had_menus, menus) && menus) championship::menus_reached();
    before = now;
}
