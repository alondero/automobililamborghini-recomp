// Host side of the guest calls made by guest/race_setup.c and
// guest/race_camera.c, the source replacements for the USA race setup body
// boot_pad_apply_calibration and the race cameras func_80032450. All of them
// run synchronously on the game thread and receive no guest pointer.
// Request order and failure behavior: docs/race-core-source.md.
#include "lambo_guest_calls.h"
#include "lambo_rain.h"
#include "../guest/race_seam.h"

extern "C" {
unsigned int lambo_camera_height_bits(unsigned int authored_bits, uint8_t* rdram);
unsigned int lambo_camera_scale_bits(unsigned int authored_bits, uint8_t* rdram);
void lambo_field_count(uint8_t* rdram);
void lambo_field_grid_begin(uint8_t* rdram);
void lambo_field_grid_end(uint8_t* rdram);
void lambo_field_prepare(uint8_t* rdram);
int lambo_field_start_record(uint8_t* rdram, int entrant, int authored);
void lambo_rt_probe_sun_art(uint8_t* rdram);
void lambo_track_patch_on_track_loaded(uint8_t* rdram);
void lambo_wdc_on_track_loaded(uint8_t* rdram);
}

// One enum race_seam request in a0. An unknown request is ignored so a newer
// guest cannot run an arbitrary host path.
extern "C" void lambo_race_seam(uint8_t* rdram, recomp_context* ctx) {
    switch (static_cast<int32_t>(ctx->r4)) {
    case RACE_SEAM_SETUP_BEGIN: lambo_field_prepare(rdram); break;
    case RACE_SEAM_FIELD_COUNT: lambo_field_count(rdram); break;
    case RACE_SEAM_TRACK_LOADED:
        lambo_track_patch_on_track_loaded(rdram);
        lambo_wdc_on_track_loaded(rdram);
        lambo_rain_invalidate();
        break;
    case RACE_SEAM_GRID_BEGIN: lambo_field_grid_begin(rdram); break;
    case RACE_SEAM_GRID_END: lambo_field_grid_end(rdram); break;
    case RACE_SEAM_CAMERA_DONE: lambo_rt_probe_sun_art(rdram); break;
    default: break;
    }
}

// Authored camera distance in world units in f12, the value to use in f0.
extern "C" void lambo_race_camera_distance(uint8_t* rdram, recomp_context* ctx) {
    ctx->f0.u32l = lambo_camera_scale_bits(ctx->f12.u32l, rdram);
}

// Authored camera height above the car in f12, the value to use in f0.
extern "C" void lambo_race_camera_height(uint8_t* rdram, recomp_context* ctx) {
    ctx->f0.u32l = lambo_camera_height_bits(ctx->f12.u32l, rdram);
}

// Zero-based entrant in a0 and its authored start record in a1; the start
// record to use in v0.
extern "C" void lambo_race_grid_slot(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = static_cast<gpr>(lambo_field_start_record(rdram, static_cast<int32_t>(ctx->r4),
                                                        static_cast<int32_t>(ctx->r5)));
}
