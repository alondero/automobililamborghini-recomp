// Whole game updates in 1, 2 and 4 ticks: the guest source's own driver, engine, physics,
// movement and car contacts on a flat plane, and the clock that decides when a tick runs.
// One tick is the original game, which the parity tests prove. This test proves that more
// ticks keep its seconds, its speeds and its courses, answer the controls sooner, and let
// cars sink less into each other. docs/native-tick-rate.md.
#include "driven_car.h"
#include <functional>

extern "C" {
void func_80019D20(uint8_t*, recomp_context*);      // update_vehicles
void func_800657CC(uint8_t*, recomp_context*);      // resolve_car_contacts
void func_80065710(uint8_t*, recomp_context*);      // clear_contacts
void continue_vehicles(uint8_t*, recomp_context*);
void open_update(uint8_t*, recomp_context*);
void close_tick(uint8_t*, recomp_context*);
void take_retrace(uint8_t*, recomp_context*);
void next_tick(uint8_t*, recomp_context*);
void raise_cars(uint8_t*, recomp_context*);
void lower_cars(uint8_t*, recomp_context*);
}

constexpr uint32_t kTickShift = 0x809015dcu, kTickNumber = 0x809015e0u, kCarShapes = 0x8013e310u;
constexpr uint32_t kState = 0x800ce6acu, kPhase = 0x800ce6b0u, kPause = 0x800ce808u, kInFlight = 0x80098270u;
constexpr uint32_t kPadRecords = 0x800a39e0u, kStaticTail = 0x800a5ee0u, kCrashDelay = 0x8008c190u;
constexpr uint32_t kRival = 8, kSectors = 0x80274000u;
constexpr float kHalfLength = 220;
constexpr int kAccelerate = 0x8000, kBrake = 0x4000;

static int driver_turns, progress_turns, rumble_reports;
static bool half_passed;
static std::function<void(uint8_t*, uint32_t)> computer;    // the vehicle record
static uint32_t moving_car(uint8_t* rdram) { return kVehicles + static_cast<uint32_t>(get_half(rdram, 0x80098398u)) * kVehicleStride; }

extern "C" {
void lambo_rival_option(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }
void lambo_is_mirrored(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }
void lambo_vehicle_input(uint8_t*, recomp_context* ctx) {
    ctx->r2 = low(ctx->r5) == 2 ? 4 : low(ctx->r5) == 3 ? static_cast<gpr>(static_cast<int8_t>(low(ctx->r4) >> 8)) : 0;
}
void lambo_vehicle_observe(uint8_t*, recomp_context* ctx) { rumble_reports += low(ctx->r4) == 3; }
void lambo_half_retrace(uint8_t*, recomp_context* ctx) { ctx->r2 = half_passed; }
void func_80028250(uint8_t*, recomp_context*) { ++progress_turns; }
void func_8002D37C(uint8_t* rdram, recomp_context*) { ++driver_turns; if (computer) computer(rdram, moving_car(rdram)); }
void func_80029DCC(uint8_t* rdram, recomp_context*) { half(rdram, moving_car(rdram) + 0xac, get_half(rdram, moving_car(rdram) + 0xac) | 1); }
void func_8002A070(uint8_t* rdram, recomp_context*) {
    half(rdram, moving_car(rdram) + 0xac, get_half(rdram, moving_car(rdram) + 0xac) & ~1);
    floating(rdram, moving_car(rdram) + 0xa0, 0.0f);
}
}

struct Hands { int buttons = 0, stick = 0; };

// A race of one player, and a computer car when it is asked for.
struct Race : Car {
    std::function<void()> before_contacts, after_tick;

    Race(const std::vector<uint8_t>& base, int ticks, int steps, bool rival = false) : Car(base, 0) {
        options = {{PHYSICS_STEP_SHIFT, steps}, {PHYSICS_TICK_SHIFT, ticks}};
        driver_turns = progress_turns = rumble_reports = publications = 0;
        computer = nullptr;
        other_cars = rival;
        half(rdram, kState, 8);
        half(rdram, kPhase, 3);
        half(rdram, kPause, 0);
        half(rdram, kInFlight, 0);
        half(rdram, 0x800a3a10u, 0);
        half(rdram, 0x800a3a18u, 0);            // fully analog
        half(rdram, v, 8);                      // a car
        half(rdram, v + 0x06, rival ? int(kRival) : -1);
        half(rdram, kStaticTail, kCar);
        half(rdram, 0x800ce7acu, rival ? 2 : 1);
        half(rdram, racer(1) + 0x44, 100);      // the throttle's limit
        half(rdram, v + 0xaa, 0);
        word(rdram, 0x800bf1c4u, kSectors);
        half(rdram, 0x800b6758u, -1);           // no segment of the track was drawn
        if (!rival) return;
        // The plan of a car against others: the tail first, then the nose.
        constexpr float kAcross[] = {-90, 90, 90, -90}, kAlong[] = {-kHalfLength, -kHalfLength, kHalfLength, kHalfLength};
        for (uint32_t i = 0; i < 4; ++i) {
            floating(rdram, kCarShapes + 0x40 + i * 4, kAcross[i]);
            floating(rdram, kCarShapes + 0x50 + i * 4, kAlong[i]);
        }
        call(func_80065710);
        const uint32_t other = kVehicles + kRival * kVehicleStride;
        std::memcpy(rdram + (other - 0x80000000u), rdram + (v - 0x80000000u), kVehicleStride);
        std::memcpy(rdram + (racer(5) - 0x80000000u), rdram + (racer(1) - 0x80000000u), 0x84);
        for (uint32_t part = 0; part < 4; ++part) {
            std::memcpy(rdram + (kParts + (part + 4) * 0x40 - 0x80000000u), rdram + (kParts + part * 0x40 - 0x80000000u), 0x40);
            half(rdram, kParts + (part + 4) * 0x40 + 0x02, static_cast<int>(part + 1) % 4 + 4);
        }
        half(rdram, other + 0x02, 4);
        half(rdram, other + 0x06, -1);
        half(rdram, other + 0x0e, 4 + 5);       // the fifth racer
        half(rdram, kBodyMap + 5 * 2, kRival);
    }
    void call(recomp_func_t* body, int argument = 0) {
        recomp_context ctx{};
        ctx.r29 = address(kGuestStack);
        ctx.r4 = static_cast<gpr>(argument);
        ctx.f_odd = &ctx.f0.u32h;
        body(rdram, &ctx);
    }
    // The order of run_race_tick() in guest/game_flow.c.
    void update(const std::function<Hands(int)>& hands) {
        call(open_update);
        const int ticks = 1 << get_word(rdram, kTickShift);
        for (int tick = 0; tick < ticks; ++tick) {
            const Hands now = hands(tick);
            half(rdram, kPadRecords, now.buttons);
            byte(rdram, kPadRecords + 2, now.stick);
            expect(get_word(rdram, kTickNumber) == tick, "the number of the tick");
            call(tick == 0 ? func_80019D20 : continue_vehicles, get_half(rdram, kStaticTail));
            if (before_contacts) before_contacts();
            call(func_800657CC);
            if (after_tick) after_tick();
            call(close_tick);
        }
        expect(get_word(rdram, kTickShift) == 0 && get_word(rdram, kTickNumber) == 0, "an update leaves the original behind");
    }
    void drive(Hands hands, int updates) { for (int i = 0; i < updates; ++i) update([&](int) { return hands; }); }
    float other(uint32_t offset) { return get_float(rdram, kVehicles + kRival * kVehicleStride + offset); }
    void place_other(float x, float z, float vx, float vz) {
        const uint32_t car = kVehicles + kRival * kVehicleStride;
        floating(rdram, car + 0x14, x); floating(rdram, car + 0x1c, z);
        floating(rdram, car + 0x6c, vx); floating(rdram, car + 0x74, vz);
    }
};

static std::string at_rate(int shift) { return " at " + std::to_string(30 << shift) + " Hz"; }

constexpr std::array<int, 4> kHolds = {12, 16, 20, 25};
struct Drive { double launch, seconds_to_150, distance, braked; std::array<double, kHolds.size()> yaw, corner_speed; };

// The issue's limits are 3%; what a player feels first is the launch, the brakes and a held corner.
static Drive drive(const std::vector<uint8_t>& base, int shift) {
    Drive d{};
    Race race(base, shift, 0);
    for (int i = 0; i < 360; ++i) {
        race.drive({kAccelerate}, 1);
        if (!d.seconds_to_150 && race.speed() >= 150) d.seconds_to_150 = (i + 1) / 30.0;
        if (i == 179) d.launch = race.pace(), d.distance = race.real(0x1c);
    }
    expect(progress_turns == 360 && publications == 360 && rumble_reports == 360,
           "waypoints, telemetry and rumble happen once an update" + at_rate(shift));
    const std::vector<uint8_t> fast = race.memory;
    const auto restart = [&] { race.memory = fast; race.rdram = race.memory.data(); };
    const float start = race.real(0x1c);
    int updates = 0;
    while (race.speed() > 0 && updates < 300) race.drive({kBrake}, 1), ++updates;
    expect(updates < 300, "the brakes stop the car" + at_rate(shift));
    d.braked = race.real(0x1c) - start;
    for (size_t i = 0; i < kHolds.size(); ++i) {
        restart();
        for (int update = 0; update < 45; ++update) {
            const float before = race.heading();
            race.drive({0, kHolds[i]}, 1);
            d.yaw[i] += std::remainder(race.heading() - before, 6.283185307);
        }
        d.corner_speed[i] = race.pace();
    }
    std::cout << (30 << shift) << " Hz: launch " << d.launch << " to 150 in " << d.seconds_to_150 << " s, distance " << d.distance
              << ", brakes " << d.braked << ", corners";
    for (size_t i = 0; i < kHolds.size(); ++i) std::cout << ' ' << d.yaw[i] << '/' << d.corner_speed[i];
    std::cout << '\n';
    return d;
}

static void compare_drives(const std::vector<uint8_t>& base) {
    const Drive original = drive(base, 0);
    expect(original.seconds_to_150 > 1 && original.braked > 1000 && std::fabs(original.yaw[0]) > 0.1, "the original drives, brakes and turns");
    for (int shift = 1; shift <= 2; ++shift) {
        const Drive d = drive(base, shift);
        expect_close(d.launch, original.launch, 0.03, 0, "speed after 6 s" + at_rate(shift));
        expect_close(d.seconds_to_150, original.seconds_to_150, 0.03, 0, "time to 150" + at_rate(shift));
        expect_close(d.distance, original.distance, 0.03, 0, "distance after 6 s" + at_rate(shift));
        expect_close(d.braked, original.braked, 0.03, 0, "stopping distance" + at_rate(shift));
        for (size_t i = 0; i < kHolds.size(); ++i) {
            const std::string hold = " with the stick held at " + std::to_string(kHolds[i]) + at_rate(shift);
            expect_close(d.yaw[i], original.yaw[i], 0.03, 0, "turn" + hold);
            expect_close(d.corner_speed[i], original.corner_speed[i], 0.03, 0, "speed" + hold);
        }
    }
}

// The steps of one car, with another one's between them, are the steps of a whole update.
static void spread_equals_whole(const std::vector<uint8_t>& base) {
    const auto run = [&](int ticks, int steps) {
        Race race(base, ticks, steps, true);
        race.place_other(0, 90000, 0, 0);
        // In the original a car out of gear gets the torque of the car before it.
        half(race.rdram, kVehicles + kRival * kVehicleStride + 0xa8, 1);
        int update = 0;
        computer = [&](uint8_t* rdram, uint32_t car) {
            half(rdram, car + 0xaa, std::min(100, update * 10));
            const int steering = update < 90 ? 0 : update < 150 ? 9 : -7;
            half(rdram, car + 0xb2, steering);
            half(rdram, 0x80098694u, steering);
            floating(rdram, car + 0xa0, update > 170 ? 12.0f : 0.0f);
            half(rdram, car + 0xac, update > 170);
        };
        for (; update < 200; ++update) race.drive({kAccelerate, update % 40 - 20}, 1);
        expect(driver_turns == 200, "a computer drives once an update");
        std::array<float, 10> end;
        constexpr uint32_t kFields[] = {0x14, 0x18, 0x1c, 0x40, 0x44, 0x6c, 0x70, 0x74, 0x24, 0xd0};
        for (size_t i = 0; i < end.size(); ++i) end[i] = race.other(kFields[i]);
expect(std::fabs(end[0]) > 1000 && std::fabs(end[3]) > 0.5f, "the computer car drove and turned");
        return end;
    };
    for (int shift = 1; shift <= 2; ++shift) {
        const auto whole = run(0, shift), spread = run(shift, 0);
        expect(whole == spread, "a computer car's ticks are not the steps of its update" + at_rate(shift));
        expect(run(1, 2) == run(0, 2), "60 ticks with 120 steps");
    }
}

// How long after the stick moves the car begins to turn, in the worst case: the stick moves
// just after the controls were read.
static void steering_answer(const std::vector<uint8_t>& base) {
    for (int shift = 0; shift <= 2; ++shift) {
        Race race(base, shift, 0);
        race.drive({kAccelerate}, 200);
        const float heading = race.heading();
        int ticks = 0;
        int answer = -1;
        race.after_tick = [&] {
            ++ticks;
            if (answer < 0 && std::fabs(race.heading() - heading) > 1e-6f) answer = ticks;
        };
        // The stick is still at rest for the first tick of this update.
        race.update([&](int tick) { return Hands{kAccelerate, tick == 0 ? 0 : 80}; });
        race.drive({kAccelerate, 80}, 3);
        const double milliseconds = (answer - 1) * 1000.0 / (30 << shift);
        std::cout << (30 << shift) << " Hz: the car turns " << milliseconds << " ms after the stick\n";
        expect(answer > 0 && milliseconds <= 1000.0 / (30 << shift) + 0.01, "the answer to the stick" + at_rate(shift));
    }
}

// Half an update of throttle or brakes is half of what an update adds.
static void short_presses(const std::vector<uint8_t>& base) {
    for (int shift = 0; shift <= 2; ++shift) {
        Race race(base, shift, 0);
        race.drive({kAccelerate}, 4);
        expect(get_half(race.rdram, Car::v + 0xaa) == 40, "the throttle moves ten percent an update" + at_rate(shift));
        race.drive({}, 2);
        expect(get_half(race.rdram, Car::v + 0xaa) == 20, "and back" + at_rate(shift));
        race.drive({kBrake}, 9);
        expect_close(race.real(0xa0), 10, 0, 0.001, "the brakes after nine updates" + at_rate(shift));
        race.drive({kBrake}, 30);
        expect(race.real(0xa0) == 16.0f, "full brakes" + at_rate(shift));
        race.drive({}, 1);
        expect(race.real(0xa0) == 0.0f, "the brakes let go" + at_rate(shift));
    }
}

// Downhill, the pictures between two updates show the car on its way, and change nothing.
static void drawn_heights(const std::vector<uint8_t>& base) {
    for (int shift = 1; shift <= 2; ++shift) {
        Race race(base, shift, 0);
        race.drive({kAccelerate}, 200);
        crest_z = race.real(0x1c);
        race.drive({kAccelerate}, 40);
        std::vector<double> drawn;
        race.after_tick = [&] {
            const float height = race.real(0x18);
            race.call(raise_cars);
            drawn.push_back(race.real(0x18));
            race.call(lower_cars);
            expect(race.real(0x18) == height, "drawing leaves the height alone" + at_rate(shift));
        };
        race.drive({kAccelerate}, 10);
        crest_z = 1e9f;
        const double step = (drawn.back() - drawn.front()) / double(drawn.size() - 1);
        expect(step < -5.0 / (1 << shift), "the car drives downhill" + at_rate(shift));
        for (size_t i = 1; i < drawn.size(); ++i)
            expect_close(drawn[i] - drawn[i - 1], step, 0.1, 0, "height from one tick to the next" + at_rate(shift));
    }
}

// On a road with waves, height and tilt change evenly from one picture to the next.
static void drawn_on_waves(const std::vector<uint8_t>& base) {
    for (int shift = 1; shift <= 2; ++shift) {
        Race race(base, shift, 0);
        race.drive({kAccelerate}, 200);
        wave_height = 15;
        wave_bank = 0.02f;
        race.drive({kAccelerate}, 30);
        const int pictures = 2;     // in an update, at both rates
        std::vector<double> heights, pitches, rolls;
        race.after_tick = [&] {
            if (shift == 2 && !(get_word(race.rdram, kTickNumber) & 1)) return;
            const auto shown = [&] { return std::array<float, 5>{race.real(0x18), race.real(0x38), race.real(0x3c), race.real(0x48), race.real(0x4c)}; };
            const auto own = shown();
            race.call(raise_cars);
            const auto now = shown();
            heights.push_back(now[0]);
            pitches.push_back(std::atan2(now[1], now[2]));
            rolls.push_back(std::atan2(now[3], now[4]));
            race.call(lower_cars);
            expect(own == shown(), "drawing leaves the car alone" + at_rate(shift));
        };
        race.drive({kAccelerate}, 60);
        wave_height = wave_bank = 0;
        // What the waves themselves ask for, beside which a third of a centimetre is nothing.
        const double bend = 15 * std::pow(race.pace() / pictures / kWaveLength, 2);
        double uneven_height = 0;
        for (size_t i = 2; i < heights.size(); ++i)
            uneven_height = std::max(uneven_height, std::fabs(heights[i] - 2 * heights[i - 1] + heights[i - 2]));
        // How far a picture is from its share of the update's turn, of the largest share. The game's own tilt
        // follows the road a little late, so it cannot be nothing. A tilt that only changes with the last one has 1 or more.
        const auto uneven_turn = [&](const std::vector<double>& shown) {
            double most = 0, largest = 0;
            for (size_t end = pictures - 1; end + pictures < shown.size(); end += pictures) {
                const double share = (shown[end + pictures] - shown[end]) / pictures;
                largest = std::max(largest, std::fabs(share));
                for (int i = 1; i <= pictures; ++i) most = std::max(most, std::fabs(shown[end + i] - shown[end + i - 1] - share));
            }
            return most / largest;
        };
        const double pitch = uneven_turn(pitches), roll = uneven_turn(rolls);
        std::cout << (30 << shift) << " Hz on waves: height " << uneven_height << " cm where the road has " << bend << ", pitch " << pitch
                  << " and roll " << roll << " of a picture's share\n";
        expect(uneven_height < bend + 0.35, "the car rises evenly on waves" + at_rate(shift));
        expect(pitch < 0.5 && roll < 0.5, "the car tilts evenly on waves" + at_rate(shift));
    }
}

// Two cars that meet at speed: how far one is inside the other before the contacts part
// them, and what a hit does to their energy.
static void contacts(const std::vector<uint8_t>& base) {
    struct Hit { double depth = 0, most_energy = 0; };
    const auto hit = [&](int shift, float gap, float speed, float aside) {
        Race race(base, shift, 0, true);
        Hit result;
        race.push(0, speed);
        race.place_other(race.real(0x14) + aside, race.real(0x1c) + gap, 0, 0);
        const double before = double(speed) * speed;
        race.before_contacts = [&] {
            result.depth = std::max(result.depth, 2.0 * kHalfLength - std::fabs(race.other(0x1c) - race.real(0x1c)));
        };
        race.after_tick = [&] {
            const double energy = std::pow(race.pace(), 2) + std::pow(std::hypot(race.other(0x6c), race.other(0x74)), 2);
            result.most_energy = std::max(result.most_energy, energy / before);
        };
        race.drive({}, 20);
        race.before_contacts = nullptr;
        word(race.rdram, kCrashDelay, 5);
        race.place_other(0, 1e6f, 0, 0);
        race.drive({}, 3);
        expect(get_word(race.rdram, kCrashDelay) == 2, "the time between two crash sounds counts updates" + at_rate(shift));
        return result;
    };
    std::array<double, 3> depth{}, deepest{}, energy{};
    int meetings = 0;
    for (float speed : {60.0f, 90.0f, 130.0f}) for (float aside : {15.0f, 60.0f}) for (int place = 0; place < 8; ++place) {
        ++meetings;
        for (int shift = 0; shift <= 2; ++shift) {
            const Hit h = hit(shift, 900.0f + place * speed / 8, speed, aside);
            const auto i = static_cast<size_t>(shift);
            depth[i] += h.depth;
            deepest[i] = std::max(deepest[i], h.depth);
            energy[i] = std::max(energy[i], h.most_energy);
        }
    }
    for (size_t i = 0; i < 3; ++i)
        std::cout << (30 << i) << " Hz: cars sink " << depth[i] / meetings << " cm into each other on average and " << deepest[i]
                  << " at most, most energy " << energy[i] << '\n';
    expect(depth[0] / meetings > 20, "the cars of the original meet");
    for (size_t i = 1; i < 3; ++i) {
        expect(depth[i] < 0.7 * depth[i - 1], "cars sink less into each other" + at_rate(int(i)));
        expect(deepest[i] < 0.7 * deepest[i - 1], "the worst meeting too" + at_rate(int(i)));
        expect(energy[i] <= 1.0, "a hit adds no speed" + at_rate(int(i)));
    }
}

// The main loop: retraces come 60 times a second, and the host tells about the halves.
static void clock(const std::vector<uint8_t>& base) {
    Race race(base, 1, 0);
    uint8_t* const rdram = race.rdram;
    const auto wants = [&] {
        recomp_context ctx{};
        ctx.r29 = address(kGuestStack);
        ctx.f_odd = &ctx.f0.u32h;
        next_tick(rdram, &ctx);
        return static_cast<int>(ctx.r2);
    };
    // As the loop does: a tick, and what open_update() and close_tick() leave.
    const auto take = [&] {
        const int tick = wants();
        if (tick == 1) race.call(open_update);
        if (tick) race.call(close_tick);
        return tick;
    };
    for (int shift = 1; shift <= 2; ++shift) {
        options[PHYSICS_TICK_SHIFT] = shift;
        int updates = 0, ticks = 0;
        for (int retrace = 0; retrace < 120; ++retrace) {
            half_passed = false;
            race.call(take_retrace);
            while (const int tick = take()) ++ticks, updates += tick == 1;
            half_passed = true;
            while (const int tick = take()) ++ticks, updates += tick == 1;
        }
        expect(updates == 60 && ticks == 60 << shift, "two seconds have sixty updates" + at_rate(shift) + ": " + std::to_string(updates));
        // A late half comes with the next retrace.
        half_passed = false;
        updates = ticks = 0;
        for (int retrace = 0; retrace < 120; ++retrace) {
            race.call(take_retrace);
            while (const int tick = take()) ++ticks, updates += tick == 1;
        }
        half_passed = true;
        while (const int tick = take()) ++ticks, updates += tick == 1;
        expect(updates == 60 && ticks == 60 << shift, "no tick is lost" + at_rate(shift));
    }
    // A slow renderer: the first and the last tick wait for it, and what they miss is not made up for without end.
    options[PHYSICS_TICK_SHIFT] = 2;
    half_passed = true;
    half(rdram, kInFlight, 2);
    for (int i = 0; i < 20; ++i) race.call(take_retrace);
    expect(wants() == 0, "a new update waits for the renderer");
    half(rdram, kInFlight, 1);
    int ticks = 0;
    half_passed = false;
    while (take()) ++ticks;
    expect(ticks == 4, "after a long wait the game goes on with one update");
    race.call(take_retrace);
    expect(take() == 1, "the next update begins");
    half(rdram, kInFlight, 2);
    half_passed = true;
    for (int i = 0; i < 4; ++i) race.call(take_retrace);
    int middle = 0;
    while (take()) ++middle;
    expect(middle == 2 && get_word(rdram, kTickNumber) == 3, "the last tick waits for the renderer, and the others do not");
    half(rdram, kInFlight, 0);
    expect(take() == 2 && get_word(rdram, kTickNumber) == 0, "the update ends");

    // Where the original game goes on.
    struct { uint32_t at; int value, back; const char* what; } const cases[] = {
        {kPause, 1, 0, "the pause menu"}, {kPhase, 0, 3, "the flight to the grid"}, {kPhase, 1, 3, "leaving a race"},
        {kState, 6, 8, "the menus"}, {0x800ce6b4u, 4, 2, "the demo"}};
    for (const auto& each : cases) {
        half(rdram, each.at, each.value);
        race.call(open_update);
        expect(get_word(rdram, kTickShift) == 0, std::string(each.what) + " has the original's updates");
        half(rdram, each.at, each.back);
    }
    options[PHYSICS_TICK_SHIFT] = 0;
    race.call(take_retrace);
    expect(wants() == 0, "without the setting there are no ticks");
    for (uint32_t at : {kTickShift, kTickNumber}) expect(get_word(rdram, at) == 0, "no tick is left open");
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    compare_drives(base);
    spread_equals_whole(base);
    steering_answer(base);
    short_presses(base);
    drawn_heights(base);
    drawn_on_waves(base);
    contacts(base);
    clock(base);
    if (!failures) std::cout << "PASS native ticks\n";
    return failures != 0;
}
