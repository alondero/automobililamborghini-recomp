// Host functions behind src/lambo_race_seams.cpp, recorded in call order. The
// compiled guest reaches them through the production adapters. The oracle
// reaches them through the hooks it had before it became guest source.
#pragma once
#include "race_core_parity.h"
#include "../guest/camera_orbit.h"

namespace parity {
inline float orbit[CAMERA_PART_COUNT]; // zero for the oracle
inline int asked_view = -1; // the view the host asks for; -1 for the guest's own
inline bool steady = false; // plain answers, for a check without the oracle
}

void lambo_viewer_race_setup() {}
extern "C" {
unsigned int lambo_camera_scale_bits(unsigned int authored, uint8_t* rdram) {
    parity::record("camera distance", rdram, {authored});
    float value;
    std::memcpy(&value, &authored, 4);
    return parity::bits(value * 1.25f);
}
unsigned int lambo_camera_height_bits(unsigned int authored, uint8_t* rdram) {
    parity::record("camera height", rdram, {authored});
    float value;
    std::memcpy(&value, &authored, 4);
    if (parity::steady) return authored;
    // Wide enough to reach the climb limits, which stock height never does.
    return parity::bits(value + static_cast<float>(parity::reply(1200)) - 600.0f);
}
// The player's camera movement. The oracle has none, so these are not recorded.
int lambo_camera_control_view(uint8_t*, int, int authored) { return parity::asked_view < 0 ? authored : parity::asked_view; }
float lambo_camera_control_orbit(uint8_t*, int, int part) { return parity::orbit[part]; }
void lambo_rt_probe_sun_art(uint8_t* rdram) { parity::record("camera done", rdram, {}); }
void lambo_field_prepare(uint8_t* rdram) { parity::record("field prepare", rdram, {}); }
void lambo_field_count(uint8_t* rdram) {
    parity::record("field count", rdram, {});
    if (parity::get_half(rdram, 0x800ce6a4) == 1)
        parity::half(rdram, 0x800ce7ac, static_cast<int>(2 + parity::reply(15)));
}
void lambo_track_patch_on_track_loaded(uint8_t* rdram) { parity::record("track patch", rdram, {}); }
void lambo_wdc_on_track_loaded(uint8_t* rdram) { parity::record("track collision", rdram, {}); }
int lambo_field_roster(uint8_t* rdram) {
    parity::record("field roster", rdram, {});
    return parity::reply(8) == 0;
}
void lambo_mod_scene_reset(uint8_t* rdram, recomp_context*) { parity::record("scene reset", rdram, {}); }
void lambo_sky_panorama_start(uint8_t* rdram) { parity::record("sky begin", rdram, {}); }
void lambo_sky_extend_panorama(uint8_t* rdram) { parity::record("sky end", rdram, {}); }
float lambo_sky_sun_line(uint8_t*, int, float authored) { return authored; }
// Queries of the minimap and the large font, whose tests answer them directly.
uint32_t lambo_wdc_map_percent(uint8_t*) { std::abort(); }
uint32_t lambo_field_digit_texture(uint8_t*, int, uint32_t) { std::abort(); }
unsigned lambo_rain_active(uint8_t* rdram) {
    parity::record("rain", rdram, {});
    return parity::get_half(rdram, 0x800a2fb8) == 77 ? 2 : 0;
}
void lambo_rain_invalidate(void) { parity::calls.push_back({"rain invalidate", 0, {}}); }
}
