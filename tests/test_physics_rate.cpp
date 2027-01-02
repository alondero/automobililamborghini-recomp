// Drives one car through the engine, physics, movement and wall bodies at 30, 60 and
// 120 steps a second, on a flat plane with one straight wall. The parity tests prove
// that one step is the original game; this test proves that more steps stay close to
// it, and that the opt-in tuning reaches human cars only. docs/physics-rate.md.
#include "driven_car.h"
#include <numeric>

extern "C" void lambo_rival_option(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }

struct Drive {
    std::array<double, 6> creep;        // pace on a light throttle, from rest
    std::array<int, 3> stop;            // updates to a full stop without throttle
    std::array<double, 4> engine_lead;  // wheel rate for the engine, beyond the car's own pace
    std::array<double, 4> weave;        // speed that small corrections cost near top speed
    double facing_loss;                 // of the facing pair's length after a minute of corrections
    std::array<double, 6> wear;         // of all tires after a sideways push, in thousandths
    double launch, gear, distance, coasted, braked, turn, limit_turn, limit_speed, limit_drift, slide_drift, fall, flight, rest, wall_speed, wall_push;
};

static Drive drive(const std::vector<uint8_t>& base, int shift) {
    Drive d{};
    Car car(base, shift);
    d.rest = car.real(0x18);
    steps = publications = 0;
    car.run({100}, 180);
    std::cout << (30 << shift) << " Hz: ";
    expect(steps == 180 << shift, "steps in an update");
    expect(publications == 180, "one telemetry sample for each update");
    d.launch = car.pace();
    d.gear = get_half(car.rdram, Car::v + 0xa8);
    d.distance = car.real(0x1c);
    std::vector<uint8_t> fast = car.memory;
    const auto restart = [&] { car.memory = fast; car.rdram = car.memory.data(); car.steering = 0; car.throttle = 100; };
    car.run({}, 90);
    d.coasted = car.pace();
    restart();
    car.run({0, 16.0f}, 90);
    expect(car.speed() == 0, "full brakes stop the car");
    d.braked = car.real(0x1c) - d.distance;
    // A turn that the tires hold, and one that they do not.
    restart();
    car.run({60, 0, 1}, 45);
    d.turn = car.heading();
    expect(slips[0] == 0.0f && slips[2] == 0.0f, "no slip in a gentle turn");
    // At the limit of the tires a wrong share of slip or load makes the car spin at a
    // higher rate where the original holds; it takes a second of cornering to show.
    restart();
    car.run({60, 0, 8}, 30);
    d.limit_turn = car.heading();
    d.limit_speed = car.pace();
    d.limit_drift = car.drift();
    restart();
    car.run({60, 0, 12}, 30);
    d.slide_drift = car.drift();
    expect(*std::max_element(slips.begin(), slips.end()) > 0.0f, "slip in a hard turn");
    // One sideways push at a time, from slip that the tires hold to twice that. Wear
    // adds up the share that they let go in every step of the update.
    const auto tires = [&] { return car.real(0xd0) + car.real(0xd4) + car.real(0xd8) + car.real(0xdc); };
    for (size_t i = 0; i < d.wear.size(); ++i) {
        restart();
        half(car.rdram, 0x800ce7b0u, 1);
        car.push(6.0f + 3.0f * i, 100.0f);
        d.wear[i] = tires();
        car.run({}, 1);
        d.wear[i] = 1000 * (d.wear[i] - tires());
    }
    // A fall from a height.
    restart();
    floating(car.rdram, Car::v + 0x18, 400.0f);
    int updates = 0;
    while (car.real(0x18) > 60.0f && updates < 100) car.run({}, 1), ++updates;
    d.fall = updates;
    // Over a crest at speed, from six places in the stride of an update: updates with
    // every wheel off the road. Steps that each stood the car on the road again held
    // it down, so road contact belongs to the update.
    d.flight = 0;
    for (int place = 0; place < 6; ++place) {
        Car jumper(base, shift);
        jumper.run({100}, 300);
        crest_z = jumper.real(0x1c) + 1000.0f + 50.0f * place;
        for (int i = 0; i < 40; ++i) {
            jumper.run({100}, 1);
            d.flight += (get_half(jumper.rdram, Car::v + 0x84) & 0xf) == 0;
        }
    }
    crest_z = 1e9f;
    // Into the wall at a shallow angle.
    restart();
    floating(car.rdram, Car::v + 0x40, 0.2f);
    floating(car.rdram, Car::v + 0x44, std::sqrt(0.96f));
    const float pace = car.pace();
    car.push(0.2f * pace, 0.98f * pace);
    floating(car.rdram, Car::v + 0x14, kWallX - 600.0f);
    wall_present = true;
    car.run({60}, 40);
    expect(wall_reports > 0, "the car reaches the wall");
    expect(car.real(0x14) < kWallX, "the car stays on its side of the wall");
    d.wall_speed = car.pace();
    d.wall_push = -wall_away;

    constexpr int kThrottle[] = {2, 4, 6, 8, 12, 20};
    for (size_t i = 0; i < d.creep.size(); ++i) {
        Car slow(base, shift);
        slow.run({kThrottle[i]}, 90);
        d.creep[i] = slow.pace();
    }
    constexpr float kPace[] = {1, 3, 8};
    for (size_t i = 0; i < d.stop.size(); ++i) {
        Car slow(base, shift);
        slow.push(0, kPace[i]);
        for (d.stop[i] = 0; slow.pace() > 0 && d.stop[i] < 100; ++d.stop[i]) slow.run({}, 1);
    }
    // A driver corrects by a degree or two, all the time: here in every update, and in
    // every tenth. Steps that each answered the whole change of the steering made the
    // quick ones cost a quarter more speed at 120 Hz.
    Car straight(base, shift);
    straight.run({100}, 450);
    const std::vector<uint8_t> before = straight.memory;
    straight.run({100}, 300);
    for (size_t i = 0; i < d.weave.size(); ++i) {
        const int degrees = i % 2 ? 2 : 1, period = i < 2 ? 1 : 10;
        Car weaving(base, shift);
        weaving.memory = before;
        weaving.rdram = weaving.memory.data();
        weaving.throttle = 100;
        const auto weave = [&](int updates) {
            for (int update = 0; update < updates; ++update) {
                weaving.steering = update / period % 2 ? -degrees : degrees;
                weaving.run({100, 0, weaving.steering}, 1);
            }
        };
        weave(300);
        d.weave[i] = straight.pace() - weaving.pace();
        if (i != 2) continue;
        // Rounding shortens the facing pair with every turn, and a short pair drags on
        // all four tires. Four turns an update made each lap at 120 Hz slower than the last.
        weave(1800);
        d.facing_loss = 1e6 * (1.0 - std::hypot(double(weaving.real(0x40)), double(weaving.real(0x44))));
    }
    Car start(base, shift);
    for (double& lead : d.engine_lead) {
        start.run({100}, 30);
        lead = start.real(0x98) - 14.694 * start.pace();
    }
    std::cout << "  wear";
    for (double worn : d.wear) std::cout << ' ' << worn;
    std::cout << " weave";
    for (double lost : d.weave) std::cout << ' ' << lost;
    std::cout << " facing loss " << d.facing_loss << " creep";
    for (double pace : d.creep) std::cout << ' ' << pace;
    std::cout << " stop";
    for (int updates : d.stop) std::cout << ' ' << updates;
    std::cout << " engine lead";
    for (double lead : d.engine_lead) std::cout << ' ' << lead;
    std::cout << '\n';
    std::cout << "launch " << d.launch << " distance " << d.distance << " coast " << d.coasted << " brake " << d.braked
              << " gentle " << d.turn << " limit " << d.limit_turn << " " << d.limit_speed << " " << d.limit_drift << " slide " << d.slide_drift << " fall " << d.fall << " flight " << d.flight << " wall " << d.wall_speed
              << " push " << d.wall_push << '\n';
    return d;
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    const Drive original = drive(base, 0);
    expect(original.launch > 100 && original.gear >= 3, "the original car accelerates");
    for (int shift = 1; shift <= 2; ++shift) {
        const Drive d = drive(base, shift);
        const std::string rate = " at " + std::to_string(30 << shift) + " Hz";
        expect_close(d.rest, original.rest, 0, 1, "ride height" + rate);
        expect_close(d.launch, original.launch, 0.005, 0, "speed after 6 s" + rate);
        expect_close(d.gear, original.gear, 0, 0, "gear after 6 s" + rate);
        expect_close(d.distance, original.distance, 0.01, 0, "distance after 6 s" + rate);
        expect_close(d.coasted, original.coasted, 0.02, 0, "speed after coasting" + rate);
        // Weight reaches the front axle one step after the brakes, not one update.
        expect_close(d.braked, original.braked, 0.12, 0, "stopping distance" + rate);
        expect_close(d.turn, original.turn, 0.03, 0, "gentle turn" + rate);
        expect_close(d.limit_turn, original.limit_turn, 0.03, 0, "turn at the limit" + rate);
        expect_close(d.limit_speed, original.limit_speed, 0.03, 0, "speed at the limit" + rate);
        expect_close(d.limit_drift, original.limit_drift, 0, 0.04, "drift at the limit" + rate);
        expect_close(d.slide_drift, original.slide_drift, 0, 0.1, "drift in a slide" + rate);
        // The total: near the limit a step lets go of a push that a whole update holds.
        const auto total = [](const auto& wear) { return std::accumulate(wear.begin(), wear.end(), 0.0); };
        expect_close(total(d.wear), total(original.wear), 0.1, 0, "tire wear" + rate);
        for (size_t i = 0; i < d.weave.size(); ++i)
            expect_close(d.weave[i], original.weave[i], 0.1, 0, "speed lost to small corrections" + rate);
        expect_close(d.facing_loss, original.facing_loss, 0.5, 0, "length lost by the facing pair" + rate);
        for (size_t i = 0; i < d.creep.size(); ++i)
            expect_close(d.creep[i], original.creep[i], 0.02, 0.25, "pace on a light throttle" + rate);
        for (size_t i = 0; i < d.stop.size(); ++i)
            expect_close(d.stop[i], original.stop[i], 0, 1, "updates to a stop" + rate);
        for (size_t i = 0; i < d.engine_lead.size(); ++i)
            expect_close(d.engine_lead[i], original.engine_lead[i], 0.15, 0, "wheel rate for the engine" + rate);
        expect_close(d.fall, original.fall, 0, 0, "updates to land" + rate);
        expect_close(d.flight, original.flight, 0, 1, "updates in the air after a crest" + rate);
        expect_close(d.wall_speed, original.wall_speed, 0.1, 0, "speed after the wall" + rate);
        expect_close(d.wall_push, original.wall_push, 0.1, 1, "speed into the wall" + rate);
    }

    // Tuning, with the original's one step.
    const auto hard_turn = [&](std::map<int, int> tuning, int channel, bool wall) {
        Car car(base, 0, channel);
        for (const auto& [option, value] : tuning) options[option] = value;
        car.run({100}, 180);
        if (wall) {
            floating(car.rdram, Car::v + 0x40, 0.6f);
            floating(car.rdram, Car::v + 0x44, 0.8f);
            const float pace = car.pace();
            car.push(0.6f * pace, 0.8f * pace);
            floating(car.rdram, Car::v + 0x14, kWallX - 600.0f);
            wall_present = true;
            car.run({60}, 40);
            return double(car.pace());
        }
        car.run({60, 0, 12}, 20);
        return std::fabs(std::atan2(double(car.real(0x6c)), double(car.real(0x74))));     // course
    };
    const double plain = hard_turn({}, 1, false), scrape = hard_turn({}, 1, true);
    expect(hard_turn({{PHYSICS_GRIP, 15}}, 1, false) > plain * 1.03, "more grip turns tighter");
    expect(hard_turn({{PHYSICS_GRIP, -15}}, 1, false) < plain * 0.97, "a loose car turns wider");
    expect(hard_turn({{PHYSICS_GLANCING_WALLS, 1}}, 1, true) > scrape * 1.02, "softer walls keep more speed");
    std::cout << "tuning: turn " << plain << " grip " << hard_turn({{PHYSICS_GRIP, 15}}, 1, false) << " wall " << scrape
              << " soft " << hard_turn({{PHYSICS_GLANCING_WALLS, 1}}, 1, true) << '\n';
    const std::map<int, int> all = {{PHYSICS_GRIP, 15}, {PHYSICS_GLANCING_WALLS, 1}};
    expect(hard_turn(all, 5, false) == hard_turn({}, 5, false), "tuning must not reach computer cars");
    expect(hard_turn(all, 5, true) == hard_turn({}, 5, true), "softer walls must not reach computer cars");

    if (!failures) std::cout << "PASS physics rates and tuning\n";
    return failures != 0;
}
