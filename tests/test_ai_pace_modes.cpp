// The player's choices for the computer drivers, through the real guest source and the
// real host answers: a fair pace does not know where the player is, the pack keeps
// within its limit, and the slipstream works only where it should. That Original is the
// ROM's own catch-up control is the work of test_pace_control_parity.cpp.
// docs/rivals.md.
#include "driven_car.h"
#include "../src/lambo_config.h"
#include "../src/lambo_rivals.h"
#include "../guest/rival_options.h"
#include <set>

extern "C" void func_80009158(uint8_t*, recomp_context*);

static std::map<lambo::config::Choice, int> choices;
static int skill = 100;
namespace lambo::config {
int choice(Choice which) { return choices[which]; }
int number(Number) { return skill; }
}
using lambo::config::Choice;

constexpr int kCars = 6, kLeader = 6;
constexpr uint32_t kWaypoints = 0x80273000u, kRoutes = 0x80121750u;
struct Race {
    std::vector<uint8_t> memory;
    uint8_t* rdram;
    explicit Race(const std::vector<uint8_t>& base, int difficulty = 1, int mode = 2) : memory(base), rdram(memory.data()) {
        half(rdram, 0x800ce6b0u, 3);            // racing
        half(rdram, 0x800ce808u, 0);            // no pause menu
        half(rdram, 0x800ce6b4u, mode);
        half(rdram, 0x800ce6a4u, 1);            // players
        half(rdram, 0x800ce7acu, kCars);
        half(rdram, 0x800ce79cu, difficulty);
        half(rdram, 0x8009873au, difficulty ? 90 : 75);
        half(rdram, 0x80098736u, kLeader);
        word(rdram, 0x800bf1c8u, kWaypoints);
        half(rdram, kRoutes, 0);
        half(rdram, kRoutes + 2, 39);
        for (uint32_t i = 0; i < 40; ++i) {     // in metres, unlike a car's place: along x, ten apart and twenty wide
            floating(rdram, kWaypoints + i * 16, 10.0f * float(i));
            floating(rdram, kWaypoints + i * 16 + 4, 5.0f);
            half(rdram, kWaypoints + i * 16 + 8, 20);
        }
        for (int channel = 1; channel <= kCars; ++channel) {
            const uint32_t r = racer(static_cast<uint32_t>(channel));
            half(rdram, kBodyMap + static_cast<uint32_t>(channel) * 2, channel);
            half(rdram, vehicle(static_cast<uint32_t>(channel)) + 0x0e, channel == 1 ? 1 : channel + 4);
            half(rdram, r + 0x04, kCars + 1 - channel);
            half(rdram, r + 0x36, kCars + 1 - channel);
            half(rdram, r + 0x2e, 5000);
            floating(rdram, r + 0x38, 100.0f);
            floating(rdram, r + 0x3c, 100.0f);
            half(rdram, r + 0x44, 100);
            place(channel, 250.0f);
        }
    }
    void place(int channel, float progress) {
        const uint32_t r = racer(static_cast<uint32_t>(channel));
        half(rdram, r + 0x0a, int(progress / 100));
        floating(rdram, r + 0x1c, progress - 100.0f * float(int(progress / 100)));
    }
    void run(int updates) {
        for (int i = 0; i < updates; ++i) {
            recomp_context ctx{};
            ctx.r29 = address(kGuestStack);
            ctx.f_odd = &ctx.f0.u32h;
            func_80009158(rdram, &ctx);
        }
    }
    float field(int channel, uint32_t offset) { return get_float(rdram, racer(static_cast<uint32_t>(channel)) + offset); }
    float pace(int channel) { return field(channel, 0x38); }
    float grip(int channel) { return field(channel, 0x48); }
    float ratio(int channel) { return field(channel, 0x4c); }
    int mistake(int channel) { return get_half(rdram, racer(static_cast<uint32_t>(channel)) + 0x2e); }
};

static void fair(const std::vector<uint8_t>& base) {
    choices = {{Choice::AiPaceMode, RIVAL_PACE_FAIR}};
    for (const int difficulty : {0, 1}) {
        for (const int percent : {50, 85, 100, 120}) {
            skill = percent;
            std::array<float, kCars + 1> grip{}, ratio{};
            std::array<int, kCars + 1> mistake{};
            bool first = true;
            for (const int gap : {0, 1, 5, 20, 36, 75, 150, 200}) {
                for (const int sign : {1, -1}) {    // the player behind the field, and in front
                    Race race(base, difficulty);
                    for (int channel = 2; channel <= kCars; ++channel) race.place(channel, 300.0f + float(channel));
                    race.place(1, 300.0f - float(sign * gap));
                    race.run(200);
                    for (int channel = 2; channel <= kCars; ++channel) {
                        const auto c = std::size_t(channel);
                        if (first) grip[c] = race.grip(channel), ratio[c] = race.ratio(channel), mistake[c] = race.mistake(channel);
                        expect(race.grip(channel) == grip[c] && race.ratio(channel) == ratio[c] && race.mistake(channel) == mistake[c],
                               "a fair pace changes with a gap of " + std::to_string(sign * gap));
                        expect(race.grip(channel) == 0.0f && race.ratio(channel) >= 1.01f, "a fair car gets extra grip or gearing");
                    }
                    first = false;
                }
            }
        }
        float before = 0;
        for (const int percent : {50, 60, 85, 100}) {
            skill = percent;
            Race race(base, difficulty);
            race.run(1);
            expect(race.pace(3) > before, "pace rises with skill");
            expect(race.pace(3) < race.pace(6), "the drivers of one field differ");
            before = race.pace(3);
        }
    }
    skill = 100;
}

static void pack(const std::vector<uint8_t>& base) {
    choices = {{Choice::AiPaceMode, RIVAL_PACE_PACK}};
    for (const int percent : {60, 100, 120}) {
        skill = percent;
        choices[Choice::AiPaceMode] = RIVAL_PACE_FAIR;
        Race own(base);
        own.run(1);
        choices[Choice::AiPaceMode] = RIVAL_PACE_PACK;
        float before = 0;
        for (const int lead : {-200, -20, -5, 0, 5, 20, 200}) {     // of the player over the car
            Race race(base);
            for (int channel = 2; channel <= kCars; ++channel) race.place(channel, 300.0f);
            race.place(1, 300.0f + float(lead));
            race.run(600);
            for (int channel = 2; channel <= kCars; ++channel) {
                expect(std::fabs(race.pace(channel) - own.pace(channel)) <= 4.001f, "the pack changes a pace by four at most");
                expect(race.pace(channel) <= 100.0f && race.grip(channel) == 0.0f, "a rival keeps to the car's own limits");
            }
            expect(race.pace(3) >= before, "a rival is no slower when the player leads by more");
            before = race.pace(3);
        }
    }
    skill = 100;
    Race race(base);
    race.run(1);
    const float settled = race.pace(3);
    race.place(1, 290.0f);
    race.run(1);
    expect(std::fabs(race.pace(3) - settled) <= 0.051f, "a rival's pace changes slowly");
}

// A driver of their own pace who makes no way for some seconds goes back to the road, at the
// last place where the car was on it. The original has nothing like it.
static void stranded(const std::vector<uint8_t>& base) {
    constexpr int kCar3 = 3;
    const auto race_on_road = [&](int mode) {
        choices = {{Choice::AiPaceMode, mode}};
        Race race(base);
        for (int channel = 1; channel <= kCars; ++channel) {
            half(race.rdram, racer(uint32_t(channel)) + 0x0e, 5 * channel);
            floating(race.rdram, vehicle(uint32_t(channel)) + 0x14, 5000.0f * float(channel));
            floating(race.rdram, vehicle(uint32_t(channel)) + 0x1c, 500.0f);
        }
        race.run(1);
        // Car 3 leaves the road and its waypoint is now one that is far away.
        const uint32_t car = vehicle(kCar3);
        half(race.rdram, racer(kCar3) + 0x0e, 30);
        floating(race.rdram, racer(kCar3) + 0x18, 55.0f);
        floating(race.rdram, car + 0x14, -9000.0f);
        floating(race.rdram, car + 0x18, -192966.0f);
        floating(race.rdram, car + 0x6c, 12.0f);
        floating(race.rdram, car + 0xe4, -500.0f);
        return race;
    };
    const auto at = [](Race& race) { return get_float(race.rdram, vehicle(kCar3) + 0x14); };
    for (const int mode : {RIVAL_PACE_FAIR, RIVAL_PACE_PACK}) {
        Race race = race_on_road(mode);
        race.run(200);
        expect(at(race) == -9000.0f, "a driver gets some seconds to come back alone");
        race.run(60);
        const uint32_t car = vehicle(kCar3);
        expect(at(race) == 15000.0f && get_float(race.rdram, car + 0x1c) == 500.0f, "a stranded car goes back to the last place on the road");
        expect(get_float(race.rdram, car + 0x18) > -1000.0f, "and stands on the ground");
        expect(get_float(race.rdram, car + 0x6c) == 0.0f && get_float(race.rdram, car + 0xe4) == 0.0f, "it stands still");
        expect(get_float(race.rdram, car + 0x40) == 1.0f && get_float(race.rdram, car + 0x44) == 0.0f, "and points along the road");
        expect(get_half(race.rdram, racer(kCar3) + 0x0e) == 15, "its driver goes on from there");
    }
    {
        Race race = race_on_road(RIVAL_PACE_FAIR);
        for (int i = 0; i < 40; ++i) { race.place(kCar3, 250.0f + float(i)); race.run(20); }
        expect(at(race) == -9000.0f, "a car that makes way is left alone");
    }
    {
        Race race = race_on_road(RIVAL_PACE_FAIR);
        floating(race.rdram, vehicle(5) + 0x14, 15100.0f);      // another car comes by there
        for (int i = 0; i < 300; ++i) { race.place(5, 250.0f + float(i) / 100); race.run(1); }
        expect(at(race) == -9000.0f, "never into another car");
        floating(race.rdram, vehicle(5) + 0x14, 25000.0f);
        race.run(2);
        expect(at(race) == 15000.0f, "but as soon as there is room");
    }
    {
        Race race = race_on_road(RIVAL_PACE_ORIGINAL);
        race.run(600);
        expect(at(race) == -9000.0f, "the original drivers stay where they are");
    }
}

static void demo(const std::vector<uint8_t>& base) {
    choices = {};
    Race original(base, 1, 4);
    original.run(50);
    choices = {{Choice::AiPaceMode, RIVAL_PACE_FAIR}, {Choice::Slipstream, 1}};
    skill = 60;
    Race changed(base, 1, 4);
    changed.run(50);
    expect(original.memory == changed.memory, "the demo race stays original");
    skill = 100;
}

// The speed a car keeps after one update with another car at this place, in centimeters
// ahead and to the side; the other car moves at `share` of its speed.
static float after_tow(const std::vector<uint8_t>& base, float pace, float ahead, float aside, float share = 1.0f) {
    Car car(base, 0);
    half(car.rdram, 0x800ce7acu, 2);
    half(car.rdram, kBodyMap + 4, 9);
    const uint32_t other = vehicle(9);
    floating(car.rdram, other + 0x14, aside);
    floating(car.rdram, other + 0x1c, car.real(0x1c) + ahead);
    floating(car.rdram, other + 0x74, pace * share);
    car.push(0, pace);
    word(car.rdram, Car::v + 0x90, uint32_t(pace * 1.08f));
    car.run({100}, 1);
    return car.pace();
}

static void slipstream(const std::vector<uint8_t>& base) {
    choices = {};
    const float fast = 200.0f, slow = 130.0f;   // 216 and 140 km/h
    const float alone = after_tow(base, fast, 1000, 0);
    const float slow_alone = after_tow(base, slow, 1000, 0);
    choices = {{Choice::Slipstream, 1}};
    expect(after_tow(base, slow, 1000, 0) == slow_alone, "no slipstream below 150 km/h");
    expect(after_tow(base, fast, 2600, 0) == alone, "no slipstream beyond 25 m");
    expect(after_tow(base, fast, -1000, 0) == alone, "no slipstream from a car behind");
    expect(after_tow(base, fast, 1000, 400) == alone, "no slipstream from a car to the side");
    expect(after_tow(base, fast, 1000, 0, -1) == alone, "no slipstream from a car that comes the other way");
    expect(after_tow(base, fast, 1000, 0, 0) == alone, "no slipstream from a car that stands still");
    float before = alone;
    for (const float ahead : {2000.0f, 1000.0f, 500.0f}) {
        const float towed = after_tow(base, fast, ahead, 0);
        expect(towed > before, "a closer car gives more slipstream");
        before = towed;
    }
    // Drag takes 0.0003 of the speed in each update; the tow never gives speed of its own.
    expect(before - alone < fast * 0.0003f, "the slipstream is less than the drag");
}

static void host() {
    using namespace lambo::rivals;
    for (const int cars : {2, 6, 16}) {
        const auto original = grid(GridOrder::Original, cars, 1);
        const auto reverse = grid(GridOrder::Reverse, cars, 1);
        std::set<std::array<int, kMostCars>> orders;
        for (std::uint32_t seed = 0; seed < 50; ++seed) {
            const auto random = grid(GridOrder::Random, cars, seed);
            orders.insert(random);
            std::set<int> places(random.begin(), random.begin() + cars);
            expect(int(places.size()) == cars && *places.rbegin() == cars - 1, "every car has a place of its own");
        }
        expect(orders.size() > (cars == 2 ? 1u : 30u), "the random grid changes");
        expect(grid(GridOrder::Random, cars, 7) == grid(GridOrder::Random, cars, 7), "a seed gives one grid");
        for (int entrant = 0; entrant < cars; ++entrant)
            expect(original[std::size_t(entrant)] == entrant && reverse[std::size_t(entrant)] == cars - 1 - entrant, "original and reverse grids");
    }
    expect(turn_speed(240, 100) == 240 && mistake_ticks(25, 100) == 25, "a normal driver has the table's values");
    for (int better = 51; better <= 120; ++better)
        expect(turn_speed(240, better) > turn_speed(240, better - 1) && mistake_ticks(25, better) <= mistake_ticks(25, better - 1),
               "a better driver takes bends faster and makes shorter mistakes");
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    fair(base);
    pack(base);
    stranded(base);
    demo(base);
    slipstream(base);
    host();
    if (failures) std::cerr << failures << " checks failed\n";
    return failures != 0;
}
