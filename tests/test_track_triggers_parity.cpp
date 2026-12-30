// USA track trigger parity against its generated ROM oracle.
#include "race_core_parity.h"
using namespace parity;

extern "C" void func_8002AE94(uint8_t*, recomp_context*);
extern "C" void func_8002AE94_reference(uint8_t*, recomp_context*);
static int arcade_bonus;
extern "C" void lambo_arcade_checkpoint_bonus(uint8_t*, recomp_context* ctx) { ctx->r2 = arcade_bonus; }

extern "C" void func_80066F84(uint8_t* rdram, recomp_context* ctx) { sound(rdram, ctx); }
extern "C" void func_80075720(uint8_t* rdram, recomp_context* ctx) {
    math("square root", rdram, ctx, [](float v) { return std::sqrt(v); });
}
extern "C" void func_80075730(uint8_t* rdram, recomp_context* ctx) {
    math("sine", rdram, ctx, [](float v) { return std::sin(v); });
}
extern "C" void func_800758F0(uint8_t* rdram, recomp_context* ctx) {
    math("cosine", rdram, ctx, [](float v) { return std::cos(v); });
}
// Lap counting: sometimes completes the lap the caller is about to test.
extern "C" void func_8002A228(uint8_t* rdram, recomp_context* ctx) {
    record("count lap", rdram, {low(ctx->r4)});
    const uint32_t lap = racer(static_cast<uint32_t>(get_half(rdram, 0x800ce6aa))) + 8;
    if (reply(3) == 0) half(rdram, lap, get_half(rdram, lap) + 1);
}
extern "C" void func_8005482C(uint8_t* rdram, recomp_context* ctx) {
    record("stop clock", rdram, {low(ctx->r4)});
    for (uint32_t i = 0; i < 4; ++i)
        half(rdram, 0x80098cb0u + low(ctx->r4) * 8 + i * 2, static_cast<int>(reply(30000) + i));
}
extern "C" void func_8006AB20(uint8_t* rdram, recomp_context* ctx) { record("open pit", rdram, {low(ctx->r4)}); }

constexpr uint32_t kWaypoints = 0x80260000u;

static std::vector<uint32_t> configure(uint8_t* rdram, Random& random, unsigned index) {
    arcade_bonus = 0;
    // Every event including the unused numbers on both sides of the table.
    static const int events[] = {1, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 6, 6, 6, 15, 16, 17, 15, 16, 17, 15,
                                 18, 18, 18, 19, 19, 19, 20, 25, 26, 27, 0, 2, 7, 14, 28, -1};
    const int event = events[index % std::size(events)];
    const bool player_only = event >= 15 && event <= 17;
    const unsigned channel = random.chance(player_only ? 85 : 55) ? 1 + random.below(4) : 5 + random.below(12);
    const unsigned car = (channel * 5 + index) % 64;
    const uint32_t v = vehicle(car), r = racer(channel);
    pattern_tables(rdram);
    half(rdram, 0x80098398, static_cast<int>(car));
    half(rdram, 0x800ce6aa, static_cast<int>(channel));
    half(rdram, 0x800ce6a4, random.chance(5) ? 0 : random.between(1, 4));
    half(rdram, 0x800ce6b4, player_only && random.chance(80) ? 1 : random.between(0, 4));
    half(rdram, 0x800ce6b0, 2);
    half(rdram, 0x800ce6b2, 77);
    half(rdram, 0x800ce6ba, random.between(0, 5));
    const int laps = random.between(1, 8), circuit = random.between(0, 5);
    half(rdram, 0x800ce78c, laps);
    half(rdram, 0x800ce794, circuit);
    half(rdram, 0x800ce79c, random.between(0, 1));
    half(rdram, 0x800ce7a8, random.chance(event == 6 || event == 19 ? 85 : event == 1 || player_only ? 50 : 15));
    half(rdram, 0x800ce7b0, random.chance(85));
    half(rdram, 0x800ce7b8, random.chance(15));
    half(rdram, 0x800986c8, random.between(0, 3));
    half(rdram, 0x800986d8, random.between(0, 2));
    half(rdram, 0x800986ae + channel * 2, random.chance(70) ? 0 : 9);
    const int lap_now = random.between(1, laps + 1);
    half(rdram, 0x800ce76a, event == 1 ? (random.chance(80) ? 0 : 2)
                                       : random.chance(75) ? event - 14 : random.between(0, 3));
    half(rdram, 0x800ce76c, lap_now);
    half(rdram, 0x800ce76e, random.between(0, 90));

    for (unsigned c = 0; c < 17; ++c) half(rdram, racer(c) + 2, random.pick({0, 1, 1, 1, 2, 3}));
    half(rdram, r + 0x02, random.pick({0, 0, 1, 2, 3}));
    half(rdram, r + 0x04, random.pick({1, 1, 2, 3, 6, 16}));
    half(rdram, r + 0x08, laps + random.pick({-3, -2, -1, 0, 0, 1, 1, 1}));
    half(rdram, r + 0x0a, random.chance(85) ? lap_now : lap_now + 1);
    half(rdram, r + 0x2e, random.pick({-20, 0, 1, 900}));
    half(rdram, r + 0x36, random.between(1, 6));
    half(rdram, r + 0x50, random.between(0, 3));
    half(rdram, r + 0x52, random.chance(80));
    floating(rdram, r + 0x58, random.range(2.0f, 40.0f));
    half(rdram, v + 0x0e, static_cast<int>(channel));
    word(rdram, v + 0x90, static_cast<uint32_t>(random.pick({0, 60, 61, 200})));

    // Distinct route links, so following the wrong one is visible.
    const int route = random.between(0, 9), waypoint = random.between(0, 60);
    half(rdram, r + 0x0c, route);
    for (uint32_t i = 0; i < 20; ++i) {
        const uint32_t row = 0x80121750u + i * 0x10;
        for (uint32_t j = 0; j < 8; ++j) half(rdram, row + j * 2, static_cast<int>(i * 40 + j * 3));
        half(rdram, row + 8, static_cast<int>((i * 3 + 1) % 20));
        half(rdram, row + 10, static_cast<int>((i * 7 + 2) % 20));
    }
    word(rdram, 0x800bf1c8, kWaypoints);
    half(rdram, 0x800ce688, waypoint);
    const uint32_t point = kWaypoints + static_cast<uint32_t>(waypoint) * 0x10;
    const float x = random.range(-900.0f, 900.0f), z = random.range(-900.0f, 900.0f);
    const float width = random.range(5.0f, 40.0f);
    floating(rdram, point, x);
    floating(rdram, point + 4, z);
    half(rdram, point + 8, static_cast<int>(width));
    floating(rdram, v + 0x14, (x + random.range(-0.6f, 0.6f) * width) * 100.0f);
    floating(rdram, v + 0x1c, (z + random.range(-0.6f, 0.6f) * width) * 100.0f);
    for (uint32_t i = 0; i < 6 * 0x30; i += 4)
        floating(rdram, 0x801e9eccu + i, i % 16 == 12 ? random.range(-3.2f, 3.2f) : random.range(-90000.0f, 90000.0f));
    const auto holder = [&] { return random.pick({0, 0, 7, static_cast<int>(channel)}); };
    half(rdram, 0x80098efc, holder());
    half(rdram, 0x80098f00, holder());
    // Only the low halfwords carry the arguments.
    const uint32_t noise = random.chance(20) ? 0x00050000u : 0;
    return {static_cast<uint32_t>(event & 0xffff) | (noise ? noise : static_cast<uint32_t>(event) & 0xffff0000u),
            random.chance(90) ? 1u : 0u};
}

static bool bonus_checks(const std::vector<uint8_t>& base) {
    auto memory = base;
    uint8_t* rdram = memory.data();
    half(rdram, 0x80098398, 0);      // now_vehicle
    half(rdram, 0x800ce6aa, 1);      // now_channel
    half(rdram, 0x800ce6a4, 1);      // player_count
    half(rdram, 0x800ce6b4, 1);      // MODE_ARCADE
    half(rdram, 0x800ce78c, 4);      // lap_count
    half(rdram, 0x800ce794, 0);      // circuit
    half(rdram, 0x800ce79c, 0);      // difficulty
    half(rdram, 0x800ce7a8, 0);      // forward
    half(rdram, 0x800ce76c, 1);      // checkpoint_lap_now
    half(rdram, 0x800ce76e, 50);     // arcade_time
    half(rdram, 0x800894d8, 4);      // checkpoint_count[0]
    half(rdram, racer(1) + 0x08, 1); // lap
    half(rdram, racer(1) + 0x0a, 1); // checkpoint_lap
    half(rdram, vehicle(0) + 0x0e, 1);
    half(rdram, 0x801212d0, 5);      // finish line checkpoint award
    half(rdram, 0x801212d8, 7);      // checkpoint 1 award
    half(rdram, 0x800ce76a, 1);      // checkpoint_index: expecting event 15
    for (int bonus : {0, 2, 4}) {
        arcade_bonus = bonus;
        half(rdram, 0x800ce76e, 50);
        half(rdram, 0x800ce76a, 1);
        half(rdram, racer(1) + 0x0a, 1);
        run(func_8002AE94, memory, {15, 1}, kNoResult);
        if (get_half(rdram, 0x800ce76e) != 50 + 7 + bonus) {
            std::cerr << "checkpoint bonus " << bonus << ": time=" << get_half(rdram, 0x800ce76e)
                      << " bonus_seen=" << arcade_bonus << '\n';
            return false;
        }
    }
    for (int bonus : {0, 2, 4}) {
        arcade_bonus = bonus;
        half(rdram, 0x800ce76e, 50);
        half(rdram, 0x800ce76a, 0);      // expecting the finish line checkpoint
        half(rdram, racer(1) + 0x08, 1);
        half(rdram, racer(1) + 0x0a, 1);
        run(func_8002AE94, memory, {1, 1}, kNoResult);
        if (get_half(rdram, 0x800ce76e) != 50 + 5 + bonus) {
            std::cerr << "finish bonus " << bonus << ": time=" << get_half(rdram, 0x800ce76e)
                      << " lap=" << get_half(rdram, racer(1) + 0x08) << '\n';
            return false;
        }
    }
    return true;
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    if (compare("track triggers", func_8002AE94, func_8002AE94_reference, base, 14800, configure,
                // Checkpoint events start at 1, so a reversed step never goes below zero.
                {0x8002ae98u, 0x8002aed8u, 0x8002aed9u})) return 1;
    if (!bonus_checks(base)) {
        std::cerr << "Arcade checkpoint bonus was not added\n";
        return 1;
    }
    return 0;
}
