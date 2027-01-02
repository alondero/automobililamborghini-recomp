// USA catch-up pace control parity against its generated ROM oracle.
#include "race_core_parity.h"
using namespace parity;

extern "C" void func_80009158(uint8_t*, recomp_context*);
extern "C" void func_80009158_reference(uint8_t*, recomp_context*);

static std::vector<uint32_t> configure(uint8_t* rdram, Random& random, unsigned index) {
    if (index % 4 != 0) {  // later updates of the same race
        half(rdram, 0x80098736, random.chance(80) ? get_half(rdram, 0x80098736) : 1);
        return {};
    }
    pattern_tables(rdram);
    const int players = random.pick({1, 1, 1, 2, 3, 4});
    const int cars = random.chance(3) ? 0 : players == 1 ? random.pick({1, 2, 6, 6, 8, 9, 16}) : random.between(players, 4);
    half(rdram, 0x800ce6b0, random.chance(95) ? 3 : 2);
    half(rdram, 0x800ce808, random.chance(4));
    half(rdram, 0x800ce6b4, random.between(0, 4));
    half(rdram, 0x800ce6a4, players);
    half(rdram, 0x800ce7ac, cars);
    half(rdram, 0x800ce79c, random.between(0, 1));
    half(rdram, 0x800ce7b4, random.chance(60));
    half(rdram, 0x80098732, random.pick({0, 0, 3, 5, 6, 40, -4}));
    half(rdram, 0x8009873a, random.pick({75, 90, 95, 100}));
    // Sometimes a channel outside the field, which only a field of one shows.
    const int leader = cars == 1 ? 2 : random.between(1, cars > 0 ? cars : 1);
    half(rdram, 0x80098736, leader);
    // The leader has the largest progress, so every measured gap is positive.
    const float lead = random.pick({120, 139, 200, 450}) + random.range(0.0f, 40.0f);
    const float spread = static_cast<float>(random.pick({2, 6, 30, 130}));
    for (int channel = 0; channel <= 16; ++channel) {
        const uint32_t r = racer(static_cast<uint32_t>(channel));
        const int car = (channel * 5 + static_cast<int>(index)) % 64;
        half(rdram, kBodyMap + static_cast<uint32_t>(channel) * 2, car);
        half(rdram, vehicle(static_cast<uint32_t>(car)) + 0x0e,
             channel <= players && !random.chance(10) ? channel : channel + 4);
        const float progress = channel == leader ? lead : std::max(0.0f, lead - random.range(0.0f, spread));
        const int laps = static_cast<int>(progress / 100.0f);
        half(rdram, r + 0x04, random.chance(20) ? 1 : random.between(1, cars > 0 ? cars : 1));
        half(rdram, r + 0x0a, laps);
        floating(rdram, r + 0x1c, progress - static_cast<float>(laps) * 100.0f);
        floating(rdram, r + 0x20, progress);  // a channel past the field keeps its old value
        half(rdram, r + 0x2e, random.pick({-200, 0, 5000, 32767}));
        half(rdram, r + 0x36, random.between(1, cars > 0 ? cars : 1));
        const float pace = random.range(70.0f, 112.0f);
        floating(rdram, r + 0x38, random.chance(20) ? 100.0f : pace);
        floating(rdram, r + 0x3c, random.chance(20) ? 100.0f : random.range(90.0f, 112.0f));
        floating(rdram, r + 0x40, random.range(-0.2f, 0.2f));
        half(rdram, r + 0x44, static_cast<int>(pace) + random.between(-1, 2));
        half(rdram, r + 0x50, random.chance(25) ? 1 : 0);
    }
    return {};
}

extern "C" {
void lambo_rival_option(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }
// Only drivers with a pace of their own are put back on the road.
static void not_for_the_original() { std::cerr << "FAIL: an original driver is put back on the road\n"; std::_Exit(1); }
void func_80014100(uint8_t*, recomp_context*) { not_for_the_original(); }
void func_80014390(uint8_t*, recomp_context*) { not_for_the_original(); }
void func_80075720(uint8_t*, recomp_context*) { not_for_the_original(); }
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return compare("pace control", func_80009158, func_80009158_reference, base, 6000, configure,
                   // A gap already known to exceed the limit by one stays positive after the limit is taken off.
                   // An empty field never enters the loop that tests it a second time.
                   {0x80009288u + 1u, 0x80008f2cu + 1u}, 4);
}
