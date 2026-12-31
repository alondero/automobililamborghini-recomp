#include "lambo_mod_gameplay.h"
#include "lambo_weather.h"
#include "librecomp/addresses.hpp"

namespace {
uint32_t maneuver_cap_address = 0;
uint32_t rain_address = 0;

// The port's own choice for this race. While there is one, a mod's words are not read.
bool chosen = false;
lambo::weather::State chosen_state;
uint32_t chosen_rain = 0;

bool racing(uint8_t* rdram) {
    return rdram && MEM_H(0, int32_t(0x800CE6AC)) == 8 && MEM_H(0, int32_t(0x800CE6B4)) != 4;
}
}

namespace lambo::weather {
void set_chosen(const State& state, std::uint32_t rain) {
    chosen = true;
    chosen_state = state;
    chosen_rain = rain;
}

void clear_chosen() { chosen = false; }

Now now(std::uint8_t* rdram) {
    if (!racing(rdram)) return {};
    if (chosen) return {true, chosen_state};
    if (lambo_night_active(rdram)) return {false, {0, 1, false}};
    return {false, {0, 0, lambo_rain_settings(rdram) != 0}};
}
}

extern "C" void lambo_register_ai_maneuver_cap_v1(uint8_t*, recomp_context* ctx) {
    const uint32_t address = static_cast<uint32_t>(ctx->r4);
    ctx->r2 = 0;
    if (address != 0 &&
        ((address & 3u) != 0 || address < 0x80000000u || address >= 0xA0000000u ||
         uint64_t(address) + sizeof(uint32_t) > 0x80000000ull + recomp::mem_size))
        return;
    maneuver_cap_address = address;
    ctx->r2 = 1;
}

extern "C" unsigned lambo_ai_maneuver_cap(uint8_t* rdram) {
    if (chosen) return lambo::weather::ai_throttle_cap(chosen_state);
    if (maneuver_cap_address == 0)
        return 100;
    const uint32_t value = static_cast<uint32_t>(
        MEM_W(0, static_cast<int32_t>(maneuver_cap_address)));
    return value <= 100 ? value : 100;
}

extern "C" void lambo_reset_mod_gameplay_bridges(void) {
    maneuver_cap_address = 0;
    rain_address = 0;
    chosen = false;
}

extern "C" void lambo_register_rain_v1(uint8_t*, recomp_context* ctx) {
    const uint32_t address = static_cast<uint32_t>(ctx->r4);
    ctx->r2 = 0;
    if (address != 0 &&
        ((address & 3u) != 0 || address < 0x80000000u || address >= 0xA0000000u ||
         uint64_t(address) + sizeof(uint32_t) > 0x80000000ull + recomp::mem_size))
        return;
    rain_address = address;
    ctx->r2 = 1;
}

extern "C" unsigned lambo_rain_settings(uint8_t* rdram) {
    if (chosen) return chosen_rain;
    if (rain_address == 0) return 0;
    const uint32_t value = static_cast<uint32_t>(MEM_W(0, static_cast<int32_t>(rain_address)));
    if ((value & ~0x17F03u) || (value & 3u) > 2 || ((value >> 8) & 127u) > 100) return 0;
    return value;
}

// The weather loader publishes one exact tagged value for Night. Old packages
// published zero for both dry and night, but set the full JP fog tuple at night.
extern "C" unsigned lambo_night_active(uint8_t* rdram) {
    if (!racing(rdram)) return 0;
    if (chosen) return chosen_state.dark >= 0.5f;
    if (!rain_address) return 0;
    const auto value = MEM_W(0, int32_t(rain_address));
    return value == (1 << 17) || (value == 0 &&
        MEM_H(0, int32_t(0x800A39C0)) == 850 && MEM_H(0, int32_t(0x800A39C2)) == 999 &&
        (uint32_t(MEM_W(0, int32_t(0x800A39C4))) >> 8) == 0x07070B);
}
