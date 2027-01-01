#include "lambo_race_hud_model.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "lambo_car_card.h"

namespace lambo::race_hud {
namespace {
constexpr float kLap = 100.0f;
// A larger step in one update is the finish line, a reset or a loaded state, not driving.
constexpr float kLargestStep = 4.0f;
constexpr double kLongestGap = 99.9;
// A thousand laps; also what keeps the conversions to int defined.
bool known_progress(float progress) { return std::fabs(progress) <= 1000 * kLap; }

template <typename... Args>
std::string text(const char* format, Args... args) {
    char buffer[48];
    std::snprintf(buffer, sizeof(buffer), format, args...);
    return buffer;
}
} // namespace

std::string format_time(int ticks) {
    if (ticks < 0) return "--:--.--";
    const int seconds = ticks / race::kTicksPerSecond;
    return text("%d:%02d.%02d", seconds / 60, seconds % 60, ticks % race::kTicksPerSecond * 100 / race::kTicksPerSecond);
}

std::string format_delta(double seconds) {
    const double limited = std::clamp(seconds, -kLongestGap, kLongestGap);
    const std::string digits = text("%.2f", std::fabs(limited));
    return (digits == "0.00" ? "" : limited < 0 ? "-" : "+") + digits;
}

int shown_speed(int kmh, bool mph) { return mph ? int(double(kmh) * 0.621) : kmh; }

ShiftLights shift_lights(int engine_speed, int shift_speed) {
    if (shift_speed <= 0) return {};
    constexpr float kFirst = 0.70f, kLast = 0.96f;
    const float share = float(engine_speed) / float(shift_speed);
    ShiftLights lights;
    if (share >= kFirst) lights.lit = std::min(kShiftLights, 1 + int((share - kFirst) / (kLast - kFirst) * (kShiftLights - 1) + 0.001f));
    lights.flash = share >= 0.985f;
    return lights;
}

void DeltaTracker::update(const race::Snapshot& snapshot, const race::Player& player, const race::Car& car) {
    if (!snapshot.valid) return;
    const Key key{snapshot.course ? snapshot.course->revision : std::uint32_t(snapshot.circuit), snapshot.reversed};
    if (!known_progress(car.progress)) {
        delta_.reset();
        return;
    }
    const int lap = int(std::floor(car.progress / kLap));
    if (snapshot.race != race_) {
        race_ = snapshot.race;
        lap_ = lap;
        filled_ = 0;
        position_ = 0;
        delta_.reset();
        last_lap_.reset();
    }
    if (lap != lap_) {
        // The line. The trace is whole only when every part of the lap was driven.
        if (lap == lap_ + 1 && filled_ >= kSteps - int(kLargestStep / kLap * kSteps) && player.last_ticks > 0) {
            for (int step = filled_ + 1; step <= kSteps; ++step) trace_[std::size_t(step)] = float(player.last_ticks) / race::kTicksPerSecond;
            const auto known = references_.find(key);
            if (known != references_.end()) last_lap_ = double(player.last_ticks - known->second.ticks) / race::kTicksPerSecond;
            if (known == references_.end() || player.last_ticks < known->second.ticks) references_[key] = {trace_, player.last_ticks};
        }
        lap_ = lap;
        filled_ = 0;
        position_ = 0;
        time_ = 0;
        delta_.reset();
    }
    // Before the first crossing the game's lap clock does not stand for a lap.
    if (lap < 1 || snapshot.phase != race::Racing || car.status != race::Running || player.lap_ticks < 0) {
        delta_.reset();
        return;
    }
    const float position = car.progress - float(lap) * kLap, time = float(player.lap_ticks) / race::kTicksPerSecond;
    if (position < position_ || time < time_ || position - position_ > kLargestStep) {
        // Driving backward keeps the trace. A leap ahead leaves a hole that nothing fills,
        // so this lap cannot become the reference; it can still be compared.
        if (time < time_) { time_ = time; position_ = position; filled_ = 0; }
    } else {
        const int reached = std::min(kSteps, int(position / kLap * kSteps));
        for (int step = filled_ + 1; step <= reached; ++step) {
            const float at = float(step) * kLap / kSteps, span = position - position_;
            trace_[std::size_t(step)] = span > 0 ? time_ + (time - time_) * std::clamp((at - position_) / span, 0.0f, 1.0f) : time;
        }
        filled_ = std::max(filled_, reached);
        position_ = position;
        time_ = time;
    }
    const auto known = references_.find(key);
    delta_.reset();
    if (known == references_.end()) return;
    const float at = std::clamp(position / kLap * kSteps, 0.0f, float(kSteps));
    const int step = std::min(kSteps - 1, int(at));
    const Trace& best = known->second.trace;
    delta_ = double(time) - double(best[std::size_t(step)] + (best[std::size_t(step) + 1] - best[std::size_t(step)]) * (at - float(step)));
}

void GapTracker::update(const race::Snapshot& snapshot) {
    if (!snapshot.valid) return;
    if (snapshot.race != race_ || snapshot.clock < clock_) {
        race_ = snapshot.race;
        for (auto& history : passed_) history.clear();
    }
    clock_ = snapshot.clock;
    for (std::size_t i = 0; i < passed_.size(); ++i) {
        const race::Car& car = snapshot.cars[i];
        if (!car.present || !known_progress(car.progress) || car.progress < 0) continue;
        auto& history = passed_[i];
        const int reached = int(car.progress);
        // Nobody drives a lap between two updates: a loaded state, and the times before it are of another drive.
        if (reached > first_[i] + int(history.size()) + int(kLap) || reached < first_[i] - int(kLap)) history.clear();
        if (history.empty()) {
            first_[i] = reached;
            history.push_back(float(clock_));
        }
        while (first_[i] + int(history.size()) <= reached) history.push_back(float(clock_));
        progress_[i] = car.progress;
    }
}

std::optional<double> GapTracker::seconds(int behind, int ahead) const {
    if (behind < 0 || ahead < 0 || behind >= race::kCars || ahead >= race::kCars) return std::nullopt;
    const auto& history = passed_[std::size_t(ahead)];
    const float place = progress_[std::size_t(behind)];
    const int index = int(place) - first_[std::size_t(ahead)];
    if (passed_[std::size_t(behind)].empty() || index < 0 || index >= int(history.size())) return std::nullopt;
    const float from = history[std::size_t(index)];
    const float to = index + 1 < int(history.size()) ? history[std::size_t(index) + 1] : float(clock_);
    return std::max(0.0, clock_ - double(from + (to - from) * (place - std::floor(place))));
}

std::vector<int> race_order(const race::Snapshot& snapshot) {
    std::vector<int> order;
    for (int i = 0; i < race::kCars; ++i) if (snapshot.cars[std::size_t(i)].present) order.push_back(i);
    // The game ranks every car before the start and freezes the place of one that finished.
    const auto position = [&](int i) {
        const race::Car& car = snapshot.cars[std::size_t(i)];
        const int place = car.status == race::FinishedRace && car.place > 0 ? car.place : car.rank;
        return place > 0 ? place : race::kCars + 1;
    };
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        const int first = position(a), second = position(b);
        return first != second ? first < second : snapshot.cars[std::size_t(a)].progress > snapshot.cars[std::size_t(b)].progress;
    });
    return order;
}

std::string car_name(int category) {
    const auto* stats = car_card::stats_for_category(category);
    if (!stats) return "CAR";
    const std::string name = stats->name;
    const std::size_t space = name.find(' ');
    return space == std::string::npos ? name : name.substr(space + 1);
}

std::vector<Standing> standings(const race::Snapshot& snapshot, const GapTracker& gaps, int focus, int rows) {
    const std::vector<int> order = race_order(snapshot);
    const int count = int(order.size());
    int place = 0;
    for (int i = 0; i < count; ++i) if (order[std::size_t(i)] == focus) place = i;
    // From car to car, so that the list is in order also just after cars have overtaken each
    // other. Two cars that never passed a common place are measured from the focused car.
    std::vector<std::optional<double>> apart_by(static_cast<std::size_t>(count));
    for (const int step : {-1, 1}) {
        double total = 0;
        for (int i = place + step; i >= 0 && i < count; i += step) {
            const int near_car = order[std::size_t(i - step)], far_car = order[std::size_t(i)];
            const auto seconds = [&](int nearer) { return step < 0 ? gaps.seconds(nearer, far_car) : gaps.seconds(far_car, nearer); };
            const auto link = seconds(near_car);
            const bool known = link && (i - step == place || apart_by[std::size_t(i - step)]);
            const auto direct = known ? std::nullopt : seconds(focus);
            if (!known && !direct) continue;
            total = known ? total + *link : std::max(total, *direct);
            apart_by[std::size_t(i)] = total;
        }
    }
    std::vector<int> shown;
    if (count <= rows) {
        for (int i = 0; i < count; ++i) shown.push_back(i);
    } else if (rows > 0) {
        shown.push_back(0);
        const int first = std::clamp(place - (rows - 1) / 2, 1, count - rows + 1);
        for (int i = first; i < first + rows - 1; ++i) shown.push_back(i);
    }
    std::vector<Standing> result;
    for (const int i : shown) {
        const int index = order[std::size_t(i)];
        const race::Car& car = snapshot.cars[std::size_t(index)];
        Standing row;
        row.car = index;
        row.position = i + 1;
        row.player = car.channel > 0 && car.channel < race::kFirstComputerChannel;
        row.focus = index == focus;
        row.finished = car.status == race::FinishedRace;
        row.in_pit = car.in_pit;
        row.name = car_name(car.category);
        if (row.player) {
            const std::string& name = snapshot.player[std::size_t(car.channel - 1)].name;
            row.name = name.empty() ? text("PLAYER %d", car.channel) : name;
        }
        if (!row.focus && focus >= 0 && focus < race::kCars && snapshot.phase >= race::Racing) {
            const float apart = car.progress - snapshot.cars[std::size_t(focus)].progress;
            const auto gap = apart_by[std::size_t(i)];
            const char* sign = i < place ? "-" : "+";
            const bool level = gap && *gap < 0.05;
            if (std::fabs(apart) >= kLap) row.gap = text("%s%d LAP", sign, int(std::fabs(apart) / kLap));
            else if (gap) row.gap = text("%s%.1f", level ? "" : sign, std::min(*gap, kLongestGap));
        }
        result.push_back(std::move(row));
    }
    return result;
}

std::vector<Blip> radar(const race::Snapshot& snapshot, int focus) {
    std::vector<Blip> blips;
    if (focus < 0 || focus >= race::kCars || !snapshot.cars[std::size_t(focus)].present) return blips;
    const race::Car& self = snapshot.cars[std::size_t(focus)];
    const float length = std::hypot(self.forward_x, self.forward_z);
    if (!(length > 0.01f)) return blips;
    const float fx = self.forward_x / length, fz = self.forward_z / length;
    for (int i = 0; i < race::kCars; ++i) {
        const race::Car& car = snapshot.cars[std::size_t(i)];
        if (i == focus || !car.present) continue;
        const float dx = car.x - self.x, dz = car.z - self.z, distance = std::hypot(dx, dz);
        if (!(distance < kRadarFadeMetres)) continue;
        Blip blip;
        blip.car = i;
        const float edge = std::max(distance, kRadarMetres);
        // The left of a car that faces +z is +x.
        blip.x = (dz * fx - dx * fz) / edge;
        blip.y = (dx * fx + dz * fz) / edge;
        blip.angle = std::atan2(car.forward_z * fx - car.forward_x * fz, car.forward_x * fx + car.forward_z * fz);
        if (snapshot.mirrored) blip.x = -blip.x, blip.angle = -blip.angle;
        blip.strength = std::clamp((kRadarFadeMetres - distance) / (kRadarFadeMetres - kRadarMetres), 0.0f, 1.0f);
        blips.push_back(blip);
    }
    return blips;
}

MapFit::MapFit(const race::Course& course, float width, float height, float margin, bool mirrored) {
    const float wide = std::max(1.0f, course.high.x - course.low.x), tall = std::max(1.0f, course.high.z - course.low.z);
    scale_ = std::max(0.0f, std::min((width - 2 * margin) / wide, (height - 2 * margin) / tall));
    across_ = mirrored ? -scale_ : scale_;
    center_x_ = width / 2;
    center_y_ = height / 2;
    course_x_ = (course.low.x + course.high.x) / 2;
    course_z_ = (course.low.z + course.high.z) / 2;
}

} // namespace lambo::race_hud
