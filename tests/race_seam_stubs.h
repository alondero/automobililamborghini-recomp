// Host functions behind src/lambo_race_seams.cpp, recorded in call order. The
// compiled guest reaches them through the production adapters. The oracle
// reaches them through the hooks it had before it became guest source.
#pragma once
#include "race_core_parity.h"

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
    // Wide enough to reach the climb limits, which stock height never does.
    return parity::bits(value + static_cast<float>(parity::reply(1200)) - 600.0f);
}
void lambo_rt_probe_sun_art(uint8_t* rdram) { parity::record("camera done", rdram, {}); }
void lambo_field_prepare(uint8_t* rdram) { parity::record("field prepare", rdram, {}); }
void lambo_field_count(uint8_t* rdram) {
    parity::record("field count", rdram, {});
    if (parity::get_half(rdram, 0x800ce6a4) == 1)
        parity::half(rdram, 0x800ce7ac, static_cast<int>(2 + parity::reply(15)));
}
void lambo_track_patch_on_track_loaded(uint8_t* rdram) { parity::record("track patch", rdram, {}); }
void lambo_wdc_on_track_loaded(uint8_t* rdram) { parity::record("track collision", rdram, {}); }
void lambo_rain_invalidate(void) { parity::calls.push_back({"rain invalidate", 0, {}}); }
}
