// The arithmetic behind the native race display, and the reader that fills its input
// from guest memory. No ROM data is read and nothing is drawn.
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <vector>

#include "lambo_race_field.h"
#include "lambo_race_hud_model.h"
#include "lambo_track.h"
#include "lambo_vehicle.h"
#include "recomp.h"

// Linked with the car names; the card itself is not used.
namespace lambo::config { bool car_select_info() { return false; } }

using namespace lambo;

namespace {
void require(bool condition, const std::string& message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}
bool near(double a, double b, double tolerance = 0.02) { return std::fabs(a - b) <= tolerance; }

race::Snapshot single_race(int cars = 1) {
    race::Snapshot s;
    s.valid = true;
    s.race = 1;
    s.laps = 3;
    s.field = s.cars_present = cars;
    for (int i = 0; i < cars; ++i) {
        s.cars[size_t(i)] = {.present = true, .channel = i + 1, .rank = i + 1};
    }
    s.player[0].car = 0;
    return s;
}

// Drives one lap in `seconds` and returns the delta half way round.
struct Driver {
    race_hud::DeltaTracker tracker;
    race::Snapshot s = single_race();
    int lap = 1;
    void frame(float percent, double seconds) {
        s.cars[0].progress = float(lap) * 100 + percent;
        s.player[0].lap_ticks = int(std::lround(seconds * 60));
        tracker.update(s, s.player[0], s.cars[0]);
    }
    std::optional<double> drive(double seconds) {
        std::optional<double> middle;
        const int updates = int(seconds * 30);
        for (int i = 0; i < updates; ++i) {
            const double share = double(i) / updates;
            frame(float(share * 100), seconds * share);
            if (i == updates / 2) middle = tracker.delta();
        }
        ++lap;
        s.player[0].last_ticks = int(std::lround(seconds * 60));
        frame(0, 0);
        return middle;
    }
};

void deltas() {
    Driver d;
    require(!d.drive(60), "the first lap has nothing to compare with");
    auto middle = d.drive(66);
    require(middle && near(*middle, 3), "half way round a lap 6 s slower the delta must be +3");
    require(d.tracker.last_lap_delta() && near(*d.tracker.last_lap_delta(), 6), "the finished lap must be +6");
    middle = d.drive(54);
    require(middle && near(*middle, -3), "a slower lap must not replace the best one");
    middle = d.drive(54);
    require(middle && near(*middle, 0), "a faster lap must become the new reference");

    // A pause repeats the same sample.
    d.frame(40, 21.6);
    const auto before = d.tracker.delta();
    for (int i = 0; i < 300; ++i) d.frame(40, 21.6);
    require(before && d.tracker.delta() == before, "a pause must freeze the delta");
    // The wrong way and back again.
    d.frame(35, 25);
    require(d.tracker.delta() && *d.tracker.delta() > 5, "driving backward must cost time");

    // A lap with a leap in it (a loaded save state) may not become the reference.
    Driver leap;
    leap.drive(60);
    for (int i = 0; i < 30; ++i) leap.frame(float(i), i / 30.0);
    leap.frame(95, 2);
    leap.s.player[0].last_ticks = 120;
    ++leap.lap;
    leap.frame(0, 0);
    const auto real = leap.drive(60);
    require(real && near(*real, 0), "a lap that was not driven must not become the reference");

    // A fast car can be reported in steps of almost four percent, also over the line.
    Driver coarse;
    for (int laps = 0; laps < 2; ++laps) {
        for (int i = 0; i < 26; ++i) coarse.frame(float(i) * 100 / 26, i * 2.0);
        ++coarse.lap;
        coarse.s.player[0].last_ticks = 52 * 60;
        coarse.frame(0, 0);
    }
    require(coarse.tracker.last_lap_delta() && near(*coarse.tracker.last_lap_delta(), 0), "a lap in coarse steps was driven too");

    // Progress that is no progress leaves the lap alone.
    Driver odd;
    odd.drive(60);
    odd.frame(50, 30);
    for (float bad : {std::nanf(""), INFINITY, -INFINITY, 1e30f, -1e30f}) {
        odd.s.cars[0].progress = bad;
        odd.tracker.update(odd.s, odd.s.player[0], odd.s.cars[0]);
        require(!odd.tracker.delta(), "no delta without a place on the course");
    }
    odd.frame(51, 30.6);
    require(odd.tracker.delta() && near(*odd.tracker.delta(), 0), "and the lap goes on");

    // The other direction is another course.
    Driver both;
    both.drive(60);
    both.s.reversed = true;
    require(!both.drive(60), "a reversed course must not use the forward reference");
    require(both.drive(60).has_value(), "a reversed course must get its own reference");
    // A new race keeps the session's best lap.
    both.s.race = 2;
    both.lap = 0;
    both.frame(98, 0);
    require(!both.tracker.delta(), "there is no delta before the line");
    both.lap = 1;
    both.frame(0, 0);
    require(both.drive(60).has_value(), "the session's best lap must outlive the race");
}

void text() {
    require(race_hud::shown_speed(100, false) == 100 && race_hud::shown_speed(323, true) == 200, "speed units");
    require(race_hud::format_time(race::kNoTime) == "--:--.--" && race_hud::format_time(0) == "0:00.00" &&
            race_hud::format_time((83 * 60) + 27) == "1:23.45", "lap time text");
    require(race_hud::format_delta(0.341) == "+0.34" && race_hud::format_delta(-1.2) == "-1.20" &&
            race_hud::format_delta(-0.001) == "0.00" && race_hud::format_delta(1e9) == "+99.90", "delta text");
    require(race_hud::shift_lights(0, 7000).lit == 0 && !race_hud::shift_lights(6000, 0).flash, "no lights at idle");
    int last = 0;
    for (int speed = 0; speed <= 9000; speed += 10) {
        const auto lights = race_hud::shift_lights(speed, 7000);
        require(lights.lit >= last && lights.lit <= race_hud::kShiftLights, "the lights must fill up in order");
        require(!lights.flash || lights.lit == race_hud::kShiftLights, "only a full row may flash");
        last = lights.lit;
    }
    require(last == race_hud::kShiftLights, "every light must come on");
}

void order_and_gaps() {
    race::Snapshot s = single_race(16);
    // Ranks that are nothing like the channels.
    for (int i = 0; i < 16; ++i) s.cars[size_t(i)].rank = (i * 7) % 16 + 1;
    auto order = race_hud::race_order(s);
    require(order.size() == 16, "every car of a field of 16 must be listed");
    for (int i = 0; i < 16; ++i) require(s.cars[size_t(order[size_t(i)])].rank == i + 1, "cars must be in race order");
    s.cars[3].status = race::FinishedRace;
    s.cars[3].place = 1;
    s.cars[size_t(order[0])].rank = 2;
    require(race_hud::race_order(s)[0] == 3, "a finished car keeps its place");

    race_hud::GapTracker gaps;
    for (int rows : {3, 5, 8, 16}) {
        for (int focus = 0; focus < 16; ++focus) {
            const auto list = race_hud::standings(s, gaps, focus, rows);
            require(int(list.size()) == rows && list[0].position == 1, "the leader must head a full list");
            int focused = 0;
            for (size_t i = 0; i < list.size(); ++i) {
                focused += list[i].focus;
                require(!i || list[i].position > list[i - 1].position, "a list must not repeat a car");
            }
            require(focused == 1, "the player must be in the list");
        }
    }
    require(race_hud::standings(single_race(2), gaps, 0, 8).size() == 2, "a duel has two rows");

    // Two cars at the same speed, the second one 2 s behind; then one of them pits.
    s = single_race(3);
    for (int i = 0; i <= 600; ++i) {
        s.clock = i / 30.0;
        s.cars[0].progress = 100 + float(i) / 30;
        s.cars[1].progress = 98 + float(i) / 30;
        s.cars[2].progress = 300 + float(i) / 30;
        gaps.update(s);
    }
    require(gaps.seconds(1, 0) && near(*gaps.seconds(1, 0), 2, 0.05), "the gap must be the time between the cars");
    s.cars[2].progress = s.cars[0].progress;
    s.cars[2].rank = 2;
    race_hud::GapTracker level;
    level.update(s);
    require(race_hud::standings(s, level, 0, 8)[1].gap == "0.0" || race_hud::standings(s, level, 0, 8)[1].gap == "+0.0", "level cars");
    s.cars[2].progress = 300 + 600 / 30.0f;
    const auto still = gaps.seconds(1, 0);
    for (int i = 0; i < 90; ++i) gaps.update(s);
    require(gaps.seconds(1, 0) == still, "a pause must freeze the gap");
    s.cars[2].rank = 1; s.cars[0].rank = 2; s.cars[1].rank = 3;
    const auto rows = race_hud::standings(s, gaps, 0, 8);
    require(rows[0].gap == "-2 LAP" && rows[1].gap.empty() && rows[2].gap == "+2.0", "gaps are relative to the player");
    require(rows[1].name == "PLAYER 1", "a player without a name gets a number");

    // Car 1 passes the player's place first, and then car 2 overtakes it.
    race_hud::GapTracker passing;
    s = single_race(3);
    s.clock = 0;
    s.race = 77;
    for (int i = 0; i <= 600; ++i) {
        const float t = float(i) / 30;
        s.clock = double(t);
        s.cars[0].progress = 10 + t;                                    // the player
        s.cars[1].progress = 14 + t;
        s.cars[2].progress = t < 16 ? 13.5f + t : 29.5f + (t - 16) * 1.5f;
        passing.update(s);
    }
    s.cars[2].rank = 1; s.cars[1].rank = 2; s.cars[0].rank = 3;
    const auto chain = race_hud::standings(s, passing, 0, 8);
    require(chain[0].car == 2 && chain[1].gap == "-4.0", "the car ahead is 4 seconds away");
    require(std::stod(chain[0].gap) <= std::stod(chain[1].gap), "the leader cannot be nearer than the second car");
    const auto from_leader = race_hud::standings(s, passing, 2, 8);
    require(std::stod(from_leader[2].gap) >= std::stod(from_leader[1].gap) + 3.9, "the gaps behind add up too");
    s.phase = race::Countdown;
    for (const auto& row : race_hud::standings(s, passing, 0, 8)) require(row.gap.empty(), "no gaps before the start");

    // A leap, as from a loaded save state, was not driven: nobody can be timed over it.
    race_hud::GapTracker leaping;
    s = single_race(2);
    s.race = 78;
    for (int i = 0; i <= 60; ++i) {
        s.clock = i / 30.0;
        s.cars[0].progress = 20 + float(i) / 30;
        s.cars[1].progress = 19 + float(i) / 30;
        leaping.update(s);
    }
    require(leaping.seconds(1, 0).has_value(), "a gap before the leap");
    for (float far : {5000.0f, 99999.0f}) {
        s.cars[0].progress = far;
        leaping.update(s);
        require(!leaping.seconds(1, 0), "a leap leaves no gap");
    }
    for (float bad : {std::nanf(""), INFINITY, -1.0f, 1e30f}) { s.cars[0].progress = bad; leaping.update(s); }
    s.cars[0].progress = 30;
    for (int i = 0; i < 90; ++i) { s.clock += 1 / 30.0; s.cars[0].progress += 1 / 30.0f; s.cars[1].progress = s.cars[0].progress - 1; leaping.update(s); }
    require(leaping.seconds(1, 0) && near(*leaping.seconds(1, 0), 1, 0.05), "and the next gaps are measured again");
}

void radar() {
    race::Snapshot s = single_race(4);
    // Every heading must give the same picture of the same surroundings.
    for (int degrees = 0; degrees < 360; degrees += 15) {
        const float a = float(degrees) * 3.14159265f / 180, fx = std::sin(a), fz = std::cos(a);
        const auto place = [&](size_t i, float right, float ahead) {
            s.cars[i].x = 500 + ahead * fx - right * fz;
            s.cars[i].z = -200 + ahead * fz + right * fx;
            s.cars[i].forward_x = fx;
            s.cars[i].forward_z = fz;
        };
        place(0, 0, 0);
        place(1, 3, 0);         // alongside on the right
        place(2, 0, -18);       // behind, past the edge
        place(3, -30, 30);      // too far
        const auto blips = race_hud::radar(s, 0);
        require(blips.size() == 2, "far cars must be left out");
        require(near(blips[0].x, 0.2, 0.001) && near(blips[0].y, 0, 0.001) && blips[0].strength == 1, "a car on the right");
        require(near(blips[0].angle, 0, 0.001), "a parallel car must point ahead");
        require(near(blips[1].y, -1, 0.001) && blips[1].strength > 0 && blips[1].strength < 1, "a leaving car stays on the edge and fades");
        // In a mirrored race it is on the left, and a car that turns right turns left.
        s.cars[1].forward_x = -fz;
        s.cars[1].forward_z = fx;
        const auto right = race_hud::radar(s, 0);
        s.mirrored = true;
        const auto left = race_hud::radar(s, 0);
        s.mirrored = false;
        require(near(left[0].x, -0.2, 0.001) && near(left[0].y, 0, 0.001) && near(left[0].angle, -right[0].angle, 0.001) &&
                std::fabs(right[0].angle) > 1.5f, "the radar is mirrored with the race");
    }
    s.cars[0].forward_x = s.cars[0].forward_z = 0;
    require(race_hud::radar(s, 0).empty() && race_hud::radar(s, -1).empty() && race_hud::radar(s, 99).empty(), "a car without a heading");
}

void map() {
    race::Course course;
    course.low = {-100, -50};
    course.high = {300, 50};
    const race_hud::MapFit fit(course, 220, 200, 10);
    for (float x : {-100.0f, 300.0f}) for (float z : {-50.0f, 50.0f}) {
        const auto p = fit(x, z);
        require(p.x >= 9.99f && p.x <= 210.01f && p.z >= 9.99f && p.z <= 190.01f, "the course must stay in its box");
    }
    require(fit(-100, 0).x > fit(300, 0).x && fit(0, -50).z > fit(0, 50).z, "north is up and +x is west");
    const race_hud::MapFit mirrored(course, 220, 200, 10, true);
    for (float x : {-100.0f, 40.0f, 300.0f})
        require(near(mirrored(x, 20).x, 220 - fit(x, 20).x, 0.01) && near(mirrored(x, 20).z, fit(x, 20).z, 0.01), "the map is mirrored with the race");
}

struct Guest {
    std::vector<uint8_t> memory = std::vector<uint8_t>(0x924000);
    uint8_t* rdram = memory.data();
    static gpr at(uint32_t a) { return static_cast<gpr>(static_cast<int32_t>(a)); }
    void half(uint32_t a, int v) { MEM_H(0, at(a)) = static_cast<int16_t>(v); }
    void word(uint32_t a, uint32_t v) { MEM_W(0, at(a)) = static_cast<int32_t>(v); }
    void real(uint32_t a, float v) { uint32_t bits; std::memcpy(&bits, &v, 4); word(a, bits); }
};

void snapshot() {
    Guest g;
    constexpr uint32_t kPoints = 0x80200000u;
    uint8_t* rdram = g.rdram;
    require(!race::read_snapshot(g.rdram).valid && !race::read_course(g.rdram), "empty memory has no race");
    g.half(0x800ce6ac, 8);
    g.half(0x800ce6b4, 2);
    g.half(0x800ce6a4, 1);
    g.half(0x800ce7ac, 6);
    g.half(0x800ce6b0, 3);
    g.half(0x800a2d08, 255);
    const char name[] = "ANN LEE";
    for (uint32_t i = 0; i < sizeof(name); ++i) MEM_B(0, Guest::at(0x800a4819u + 13 + i)) = name[i];
    for (uint32_t channel = 1; channel <= 6; ++channel) {
        const uint32_t body = 7 - channel, vehicle = LAMBO_VEHICLE_BASE + body * 0x10c;
        g.half(LAMBO_FIELD_BODIES + channel * 2, int(body));
        g.half(LAMBO_RACER_FIELD(channel, active), 1);
        g.half(LAMBO_RACER_FIELD(channel, rank), int(channel));
        g.real(LAMBO_RACER_FIELD(channel, progress), 100.0f + float(channel));
        g.real(LAMBO_RACER_FIELD(channel, fuel), 40);
        g.half(vehicle + offsetof(LamboVehicleRecord, channel), int(channel));
        g.half(vehicle + offsetof(LamboVehicleRecord, throttle_demand), 50);
        g.real(vehicle + offsetof(LamboVehicleRecord, position), 250);
        for (uint32_t w = 0; w < 4; ++w) g.real(vehicle + 0xd0 + w * 4, w < 2 ? 0.27f : 0.9f);
    }
    g.real(0x8013e290, 0.54f);
    g.real(0x8013e2d0, 0.90f);
    g.half(0x80098768 + 4, 12);
    g.half(0x80098768 + 6, 30);
    g.half(0x800987f8 + 2, 60);
    // One square route, waypoint 2 on the line, and a pit lane of its own.
    g.word(0x800bf1c8, kPoints);
    const float corner[6][2] = {{0, 0}, {100, 0}, {100, 100}, {0, 100}, {10, 10}, {20, 20}};
    for (uint32_t i = 0; i < 6; ++i) { g.real(kPoints + i * 16, corner[i][0]); g.real(kPoints + i * 16 + 4, corner[i][1]); }
    g.half(kPoints + 2 * 16 + 10, 1);
    // The table has the routes of every circuit; the track's start record names the first one.
    constexpr uint32_t kHeader = 0x80210000u;
    const int route[4][8] = {{0, 300, 0, 0, -1, -1, 0, 100}, {0, 1, 2, 2, 3, -1, 0, 50}, {2, 3, 1, 1, -1, -1, 50, 50}, {4, 5, 1, 1, -1, -1, 0, 0}};
    for (uint32_t r = 0; r < 4; ++r) for (uint32_t i = 0; i < 8; ++i) g.half(0x80121750 + r * 16 + i * 2, route[r][i]);
    g.word(0x80098238, kHeader);
    g.word(kHeader + offsetof(LamboTrackHeader, starts) + offsetof(LamboStartRecord, route), 1);

    const auto before = g.memory;
    const auto s = race::read_snapshot(g.rdram);
    require(s.valid && s.cars_present == 6 && s.players == 1, "the field must be read");
    require(s.cars[0].channel == 1 && near(s.cars[0].x, 2.5) && s.cars[5].progress == 106, "each car must come from its own body");
    require(s.player[0].name == "ANN LEE" && near(s.player[0].throttle, 0.5) && s.player[0].fuel == 40, "the player's car");
    require(near(s.player[0].tire[0], 0.5) && near(s.player[0].tire[2], 1), "tire wear is a share of a new tire");
    require(s.player[0].lap_ticks == 12 * 60 + 30 && s.player[0].best_ticks == race::kNoTime, "times");
    // Signs: six curves and two sides of the pit lane.
    const auto signs = [&](int turn, int pit) {
        g.half(0x800986ce + 2, turn);
        g.half(0x800986ee + 2, pit);
        const auto player = race::read_snapshot(g.rdram).player[0];
        return std::pair{player.turn_sign, player.pit_sign};
    };
    g.half(0x800986de + 2, 45);
    g.half(0x800986fe + 2, 45);
    require(signs(0, 0) == std::pair{1, 1} && signs(5, 1) == std::pair{6, 2}, "every sign of the game");
    for (int bad : {-1, 6, 9, 10, 32767, -32768}) require(signs(bad, 0).first == 0, "no curve with an unknown picture");
    for (int bad : {-1, 2, 32767, -32768}) require(signs(0, bad).second == 0, "no pit sign with an unknown picture");
    g.half(LAMBO_RACER_FIELD(1, active), 0);
    require(!race::read_snapshot(g.rdram).cars[0].present && race::read_snapshot(g.rdram).player[0].car == -1, "a racer that is not in the race has no display");
    g.half(LAMBO_RACER_FIELD(1, active), 1);
    g.memory = before;
    const auto course = race::read_course(g.rdram);
    require(course && course->line.size() == 4 && course->pits.size() == 1 && course->pits[0].size() == 2, "the course");
    require(course->finish.x == 100 && course->finish.z == 100 && course->high.x == 100, "the finish line and the bounds");
    require(g.memory == before, "reading must not write guest memory");

    race::publish(g.rdram);
    const auto first = race::latest();
    require(first.valid && first.course && first.race == 1, "a race must be published");
    g.half(0x8008c188, 2);
    for (int i = 0; i < 30; ++i) race::publish(g.rdram);
    require(near(race::latest().clock, 1, 0.001), "the clock must follow the game's updates");
    g.half(0x800ce808, 1);
    for (int i = 0; i < 30; ++i) race::publish(g.rdram);
    require(near(race::latest().clock, 1, 0.001) && race::latest().pause.open, "a pause must stop the clock");
    require(race::latest().course == first.course, "the course must be kept while the race runs");
    // The game has seven entries. The port's eighth, the photo mode, comes with the replay.
    g.half(0x801797d0 + 7 * 2, 1);
    require(!race::read_snapshot(g.rdram).pause.entry[7], "what follows the game's entries is no entry");
    g.half(0x801797d0 + 5 * 2, 1);
    g.half(0x801797d0 + 7 * 2, 0);
    require(race::read_snapshot(g.rdram).pause.entry[5] && race::read_snapshot(g.rdram).pause.entry[7], "the photo mode is offered with the replay");
    g.half(0x800ce6ac, 4);
    race::publish(g.rdram);
    require(!race::latest().valid, "a menu has no race");
    g.half(0x800ce6ac, 8);
    g.half(0x800ce6b4, 4);
    race::publish(g.rdram);
    require(!race::latest().valid, "the demo keeps the game's own display");

    // Broken indexes, counts and pointers.
    g.half(0x800ce6b4, 2);
    for (uint32_t bad : {0u, 0x7fffffffu, 0x80923ff8u, 0xffffffffu}) {
        g.word(0x800bf1c8, bad);
        require(!race::read_course(g.rdram), "a course outside memory must be refused");
    }
    for (int bad : {-1, 64, 32767}) {
        g.half(LAMBO_FIELD_BODIES + 2, bad);
        require(!race::read_snapshot(g.rdram).cars[0].present, "a body outside the pool must be refused");
        g.half(0x800ce7ac, bad == 64 ? 17 : bad);
        require(!race::read_snapshot(g.rdram).valid, "an impossible field must be refused");
        g.half(0x800ce7ac, 6);
    }
}
} // namespace

int main() {
    deltas();
    text();
    order_and_gaps();
    radar();
    map();
    snapshot();
    std::cout << "race display arithmetic and snapshot passed\n";
}
