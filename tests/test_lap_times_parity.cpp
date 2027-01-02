// USA lap completion parity against its generated ROM oracle.
#include "menu_seam_stubs.h"
#include "retail_course.h"
using namespace parity;

PARITY_BODY(func_8002A228);

extern "C" void func_80066F84(uint8_t* rdram, recomp_context* ctx) { sound(rdram, ctx); }

static void race_time(uint8_t* rdram, uint32_t a, Random& random) {
    half(rdram, a, random.between(-9, 9));
    half(rdram, a + 2, random.between(0, 3));
    half(rdram, a + 4, random.between(0, 59));
    half(rdram, a + 6, random.between(0, 59));
}

static std::vector<uint32_t> crossing(uint8_t* rdram, Random& random, unsigned) {
    pattern_tables(rdram);
    for (uint32_t a = 0x800a4160u; a < 0x800a4870u; a += 4) word(rdram, a, random.next());
    for (uint32_t a = 0x80098760u; a < 0x80098d00u; a += 4) word(rdram, a, random.next());
    const int player = random.between(1, 4);
    const int car = random.between(0, 15), now = random.chance(70) ? car : random.between(0, 15);
    half(rdram, 0x800ce6aa, random.chance(80) ? player : random.between(5, 16));
    const uint32_t r = racer(static_cast<uint32_t>(get_half(rdram, 0x800ce6aa)));
    for (uint32_t i = 0; i < 16; ++i) half(rdram, vehicle(i) + 0x0e, random.between(1, 16));
    half(rdram, vehicle(static_cast<uint32_t>(car)) + 0x0e, random.chance(75) ? player : random.between(5, 16));
    half(rdram, 0x80098398, now);
    const int laps = random.pick({1, 3, 6, 30});
    half(rdram, 0x800ce78c, laps);
    const int lap = random.pick({0, 1, 1, 2, 2, laps, laps + 1, laps + 2, 31, 32});
    half(rdram, r + 0x08, lap);
    half(rdram, r + 0x0a, lap + random.pick({-3, -1, 0, 0, 0, 0, 0, 1}));
    half(rdram, 0x800ce6a4, random.between(1, 4));
    half(rdram, 0x800ce6b4, random.between(0, 4));
    half(rdram, 0x800ce79c, random.between(0, 1));
    half(rdram, 0x800ce7a8, random.between(0, 1));
    half(rdram, 0x800ce794, random.between(0, 5));
    half(rdram, 0x80098732, random.between(0, 4));
    for (uint32_t i = 0; i < 4; ++i) race_time(rdram, 0x80098768u + i * 8, random);
    for (uint32_t i = 0; i < 17; ++i) word(rdram, 0x8009881cu + i * 4, static_cast<uint32_t>(random.between(0, 14400)));
    word(rdram, 0x80098844, static_cast<uint32_t>(random.between(0, 14400)));
    half(rdram, 0x800a3a58, 0);
    return {static_cast<uint32_t>(car) | (random.chance(20) ? 0x55550000u : 0u)};
}

// The port is told of each lap of a player, and the save keeps its record when the port has
// the lap to beat.
static int check_port_records(const std::vector<uint8_t>& base) {
    int heard = 0, kept = 0;
    for (unsigned i = 0; i < 400; ++i) {
        Random random{0x1234567u + i * 977u};
        std::vector<uint8_t> memory = base;
        uint8_t* rdram = memory.data();
        const auto arguments = crossing(rdram, random, i);
        std::vector<uint8_t> before = memory;
        course_laps = 0;
        course_record = 1000;
        run(func_8002A228, memory, arguments, kNoResult);
        course_record = -1;
        const int vehicle_channel = get_half(rdram, vehicle(arguments[0] & 0xffffu) + 0x0e);
        if (course_laps) {
            if (course_laps != 1 || course_lap[0] != vehicle_channel - 1 || vehicle_channel > 4) {
                std::cerr << "lap of player " << course_lap[0] << " on channel " << vehicle_channel << '\n';
                return 1;
            }
            ++heard;
        }
        // The lap records of the save, of races and of time trials: 2 levels of 0x108 bytes each.
        bool same = true;
        for (uint32_t table : {0x800a4172u, 0x800a4616u})
            for (uint32_t at = table; at < table + 2 * 0x108; at += 2) same &= get_half(rdram, at) == get_half(before.data(), at);
        if (!same) {
            std::cerr << "the save changed in case " << i << '\n';
            return 1;
        }
        ++kept;
    }
    if (heard < 20) { std::cerr << "only " << heard << " laps\n"; return 1; }
    std::cout << "port records: " << heard << " laps heard, " << kept << " saves kept\n";
    return 0;
}

// A lap at another rate than the race began with beats nothing: not the lap to beat, which a
// later lap has to find unchanged, and not the save.
static int check_lap_at_another_rate(const std::vector<uint8_t>& base) {
    constexpr uint32_t kBestTicks = 0x80098844u;
    int beaten = 0;
    for (unsigned i = 0; i < 400; ++i) {
        Random random{0x1234567u + i * 977u};
        const std::vector<uint8_t> start = [&] { auto memory = base; crossing(memory.data(), random, i); return memory; }();
        Random again{0x1234567u + i * 977u};
        std::vector<uint8_t> memory = base;
        const auto arguments = crossing(memory.data(), again, i);
        if (get_half(memory.data(), 0x800ce6aa) > 4) continue;  // only players drive laps, and the best laps have room for no more
        std::vector<uint8_t> counted = memory, before = start;
        run(func_8002A228, counted, arguments, kNoResult);
        course_lap_counts = 0;
        run(func_8002A228, memory, arguments, kNoResult);
        course_lap_counts = 1;
        beaten += get_word(counted.data(), kBestTicks) != get_word(before.data(), kBestTicks);
        bool same = get_word(memory.data(), kBestTicks) == get_word(before.data(), kBestTicks);
        for (uint32_t table : {0x800a4172u, 0x800a4616u})
            for (uint32_t at = table; at < table + 2 * 0x108; at += 2) same &= get_half(memory.data(), at) == get_half(before.data(), at);
        if (!same) {
            std::cerr << "a lap at another rate is the record in case " << i << '\n';
            return 1;
        }
    }
    if (beaten < 20) { std::cerr << "only " << beaten << " records\n"; return 1; }
    return 0;
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_8002A228, base, 16000, crossing, {}) | check_port_records(base) | check_lap_at_another_rate(base);
}
