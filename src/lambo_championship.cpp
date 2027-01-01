#include "lambo_championship.h"

#include <algorithm>
#include <numeric>

#include "json/json.hpp"
#include "lambo_car_card.h"
#include "lambo_course.h"

namespace lambo::championship {
namespace {
constexpr int kVersion = 1, kCircuits = 6, kCars = 8, kPaints = 3;
constexpr int kReversed = 1, kMirrored = 2; // added up, as on the quick race page
constexpr std::array kPoints{25, 18, 15, 12, 10, 8, 6, 4, 2, 1};

int wrap(int value, int step, int count) { return ((value + step) % count + count) % count; }

std::string upper(std::string text) {
    for (char& c : text) if (c >= 'a' && c <= 'z') c = char(c - 32);
    return text;
}

std::vector<std::string> tracks(const std::vector<std::string>& courses) {
    std::vector<std::string> all;
    for (int circuit = 0; circuit < kCircuits; ++circuit) all.push_back(course::track_of(circuit, {}));
    for (const auto& title : courses) all.push_back(course::track_of(0, title));
    return all;
}
int index_of(const std::vector<std::string>& all, const std::string& one) {
    const auto found = std::ranges::find(all, one);
    return found == all.end() ? 0 : int(found - all.begin());
}
bool is_imported(const std::string& track) { return !course::has_own_slot({track, false, false, 30}); }
} // namespace

Plan first_plan() {
    Plan plan;
    for (int circuit = 0; circuit < kCircuits; ++circuit) plan.rounds.push_back({.track = course::track_of(circuit, {})});
    return plan;
}

void settle(Plan& plan, const std::vector<std::string>& courses, const std::vector<std::string>& weathers) {
    const auto all = tracks(courses);
    plan.rounds.resize(std::size_t(std::clamp(int(plan.rounds.size()), kFewestRounds, kMostRounds)));
    for (Round& round : plan.rounds) {
        if (std::ranges::find(all, round.track) == all.end()) round.track = all.front();
        if (is_imported(round.track)) round.reversed = false;
        round.laps = std::clamp(round.laps, 1, kMostLaps);
        if (!weathers.empty() && std::ranges::find(weathers, round.weather) == weathers.end()) round.weather = weathers.front();
    }
    plan.cars = std::clamp(plan.cars, kFewestCars, kMostCars);
    plan.level = std::clamp(plan.level, 0, 1);
    plan.car = std::clamp(plan.car, 0, kCars - 1);
    plan.paint = std::clamp(plan.paint, 0, kPaints - 1);
}

int points_for(int place) { return place >= 1 && place <= int(kPoints.size()) ? kPoints[std::size_t(place - 1)] : 0; }

bool Season::add_result(const std::vector<int>& order) {
    if (finished() || int(order.size()) != plan_.cars) return false;
    std::vector<int> sorted = order;
    std::ranges::sort(sorted);
    for (int i = 0; i < plan_.cars; ++i) if (sorted[std::size_t(i)] != i) return false;
    results_.push_back(order);
    return true;
}

int Season::finish(int round, int entrant) const {
    if (round < 0 || round >= this->round()) return 0;
    const auto& order = results_[std::size_t(round)];
    return int(std::ranges::find(order, entrant) - order.begin()) + 1;
}

std::string entrant_name(int entrant, const std::string& player) {
    constexpr std::array names{"MARTELLI", "OKAFOR", "LINDGREN", "DUBOIS", "KOWALSKI", "ALVAREZ", "NOVAK", "HARGREAVES",
                               "SILVEIRA", "BAUER", "JANSSEN", "MORETTI", "SORENSEN", "NAKAGAWA", "ONEILL"};
    static_assert(names.size() == std::size_t(kMostCars - 1));
    if (entrant == 0) return player.empty() ? "YOU" : player;
    return names[std::size_t(entrant - 1) % names.size()];
}

std::vector<Standing> Season::standings() const {
    std::vector<Standing> table(std::size_t(std::clamp(plan_.cars, 0, kMostCars)));
    std::vector<int> last(table.size()); // the place in the last round
    std::iota(last.begin(), last.end(), 0);
    for (std::size_t i = 0; i < table.size(); ++i) table[i].entrant = int(i);
    for (const auto& order : results_) {
        for (std::size_t place = 0; place < order.size(); ++place) {
            Standing& one = table[std::size_t(order[place])];
            one.gained = points_for(int(place) + 1);
            one.points += one.gained;
            ++one.finishes[place];
            last[std::size_t(order[place])] = int(place);
        }
    }
    std::ranges::sort(table, [&](const Standing& a, const Standing& b) {
        if (a.points != b.points) return a.points > b.points;
        if (a.finishes != b.finishes) return a.finishes > b.finishes;
        return last[std::size_t(a.entrant)] < last[std::size_t(b.entrant)];
    });
    for (std::size_t i = 0; i < table.size(); ++i) table[i].place = int(i) + 1;
    return table;
}

std::string Season::write() const {
    auto rounds = nlohmann::json::array();
    for (const Round& round : plan_.rounds)
        rounds.push_back({{"track", round.track}, {"reversed", round.reversed}, {"mirrored", round.mirrored}, {"laps", round.laps}, {"weather", round.weather}});
    return nlohmann::json{{"version", kVersion}, {"cars", plan_.cars}, {"level", plan_.level}, {"car", plan_.car}, {"paint", plan_.paint},
        {"manual", plan_.manual}, {"rounds", rounds}, {"results", results_}}.dump(2, ' ', false, nlohmann::json::error_handler_t::replace);
}

std::optional<Season> Season::read(const std::string& text) try {
    const auto document = nlohmann::json::parse(text);
    if (document.at("version") != kVersion) return {};
    Plan plan;
    plan.cars = document.at("cars");
    plan.level = document.at("level");
    plan.car = document.at("car");
    plan.paint = document.at("paint");
    plan.manual = document.at("manual");
    for (const auto& item : document.at("rounds"))
        plan.rounds.push_back({item.at("track"), item.at("reversed"), item.at("mirrored"), item.at("laps"), item.at("weather")});
    const int rounds = int(plan.rounds.size());
    if (rounds < kFewestRounds || rounds > kMostRounds || plan.cars < kFewestCars || plan.cars > kMostCars) return {};
    Season season(std::move(plan));
    for (const auto& order : document.at("results"))
        if (!season.add_result(order.get<std::vector<int>>())) return {};
    return season;
} catch (const nlohmann::json::exception&) {
    return {};
}

const char* title(Row row) {
    constexpr std::array names{"ROUNDS", "CARS", "LEVEL", "CAR", "PAINT", "GEARBOX", "ROUND", "CIRCUIT", "DIRECTION", "LAPS", "WEATHER"};
    static_assert(names.size() == std::size_t(kRows));
    return names[std::size_t(row)];
}

void Builder::step(Row row, int direction, const Choices& now) {
    Round& round = plan_.rounds[std::size_t(round_)];
    switch (row) {
    case Row::Rounds: {
        const int count = std::clamp(int(plan_.rounds.size()) + direction, kFewestRounds, kMostRounds);
        const auto all = tracks(now.courses);
        while (int(plan_.rounds.size()) < count) {
            Round next = plan_.rounds.back();   // the next course, with the same rules
            next.track = all[std::size_t(wrap(index_of(all, next.track), 1, int(all.size())))];
            if (is_imported(next.track)) next.reversed = false;
            plan_.rounds.push_back(next);
        }
        plan_.rounds.resize(std::size_t(count));
        round_ = std::min(round_, count - 1);
        break;
    }
    case Row::Cars: plan_.cars = kFewestCars + wrap(plan_.cars - kFewestCars, direction, kMostCars - kFewestCars + 1); break;
    case Row::Level: plan_.level ^= 1; break;
    case Row::Car:
        do plan_.car = wrap(plan_.car, direction, kCars);
        while (now.known && !quick_race::car_open(plan_.car, now.progress, now.all_cars)); // two are always open
        break;
    case Row::Paint: plan_.paint = wrap(plan_.paint, direction, kPaints); break;
    case Row::Gearbox: plan_.manual = !plan_.manual; break;
    case Row::Round: round_ = wrap(round_, direction, int(plan_.rounds.size())); break;
    case Row::Circuit: {
        const auto all = tracks(now.courses);
        round.track = all[std::size_t(wrap(index_of(all, round.track), direction, int(all.size())))];
        if (is_imported(round.track)) round.reversed = false;
        break;
    }
    case Row::Direction: {
        int at = (round.reversed ? kReversed : 0) + (round.mirrored ? kMirrored : 0);
        at = is_imported(round.track) ? at ^ kMirrored : wrap(at, direction, 4);
        round.reversed = at & kReversed;
        round.mirrored = at & kMirrored;
        break;
    }
    case Row::Laps: round.laps = 1 + wrap(round.laps - 1, direction, kMostLaps); break;
    case Row::Weather:
        if (!now.weathers.empty()) round.weather = now.weathers[std::size_t(wrap(index_of(now.weathers, round.weather), direction, int(now.weathers.size())))];
        break;
    case Row::Count: break;
    }
}

void Builder::settle(const Choices& now) {
    championship::settle(plan_, now.courses, now.weathers);
    if (now.known && !quick_race::car_open(plan_.car, now.progress, now.all_cars)) plan_.car = 0;
    round_ = std::clamp(round_, 0, int(plan_.rounds.size()) - 1);
}

std::string Builder::value(Row row, const Choices&) const {
    const Round& round = plan_.rounds[std::size_t(round_)];
    switch (row) {
    case Row::Rounds: return std::to_string(plan_.rounds.size());
    case Row::Cars: return std::to_string(plan_.cars);
    case Row::Level: return plan_.level ? "EXPERT" : "NOVICE";
    case Row::Car: return car_card::stats_for_category(plan_.car)->name;
    case Row::Paint: return std::to_string(plan_.paint + 1) + " OF " + std::to_string(kPaints);
    case Row::Gearbox: return plan_.manual ? "MANUAL" : "AUTOMATIC";
    case Row::Round: return std::to_string(round_ + 1) + " OF " + std::to_string(plan_.rounds.size());
    case Row::Circuit: return upper(course::title({round.track, false, false, 30}));
    case Row::Direction: return std::array{"NORMAL", "REVERSE", "MIRRORED", "REVERSE, MIRRORED"}[std::size_t((round.reversed ? kReversed : 0) + (round.mirrored ? kMirrored : 0))];
    case Row::Laps: return std::to_string(round.laps);
    case Row::Weather: return upper(round.weather);
    default: return {};
    }
}

std::string round_text(const Round& round) { return upper(course::title({round.track, round.reversed, round.mirrored, 30})); }

quick_race::Request race_of(const Plan& plan, int number, const Choices& now) {
    const Round& round = plan.rounds[std::size_t(number)];
    const auto all = tracks(now.courses);
    const int place = index_of(all, round.track), imported = place - kCircuits + 1;
    quick_race::Request request;
    request.course = std::max(imported, 0);
    request.launch[LAUNCH_PLAYERS] = 1;
    request.launch[LAUNCH_CIRCUIT] = imported > 0 ? 0 : place;
    request.launch[LAUNCH_LAPS] = round.laps;
    request.launch[LAUNCH_MODEL] = quick_race::model_of(plan.car, plan.paint);
    request.launch[LAUNCH_MODE] = 2; // a single race
    request.launch[LAUNCH_DIFFICULTY] = plan.level;
    request.launch[LAUNCH_REVERSED] = round.reversed && imported <= 0;
    request.launch[LAUNCH_MANUAL] = plan.manual;
    request.weather = now.weathers.empty() ? 0 : index_of(now.weathers, round.weather);
    request.cars = plan.cars;
    request.mirrored = round.mirrored;
    request.championship = true;
    return request;
}

} // namespace lambo::championship
