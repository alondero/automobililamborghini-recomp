// Host side of the guest calls made by guest/race_setup.c, guest/object_lists.c,
// guest/field_roster.c, guest/sky.c, guest/sun_flare.c and guest/race_camera.c, the source replacements for the USA race setup body
// boot_pad_apply_calibration and the race cameras func_80032450. All of them
// run synchronously on the game thread and receive no guest pointer.
// Request order and failure behavior: docs/race-core-source.md.
#include "lambo_replay_viewer.h"
#include "lambo_guest_calls.h"
#include "lambo_course.h"
#include "lambo_rain.h"
#include "../guest/race_seam.h"

#include <bit>

extern "C" {
unsigned int lambo_camera_height_bits(unsigned int authored_bits, uint8_t* rdram);
unsigned int lambo_camera_scale_bits(unsigned int authored_bits, uint8_t* rdram);
int lambo_camera_control_view(uint8_t* rdram, int channel, int authored);
float lambo_camera_control_orbit(uint8_t* rdram, int channel, int part);
void lambo_course_loaded(uint8_t* rdram);
void lambo_field_count(uint8_t* rdram);
void lambo_field_grid_begin(uint8_t* rdram);
void lambo_field_grid_end(uint8_t* rdram);
void lambo_field_prepare(uint8_t* rdram);
int lambo_field_roster(uint8_t* rdram);
uint32_t lambo_field_digit_texture(uint8_t* rdram, int digit, uint32_t original);
int lambo_field_start_record(uint8_t* rdram, int entrant, int authored);
void lambo_mod_scene_reset(uint8_t* rdram, recomp_context* ctx);
void lambo_rt_probe_sun_art(uint8_t* rdram);
void lambo_sky_extend_panorama(uint8_t* rdram);
void lambo_sky_panorama_start(uint8_t* rdram);
float lambo_sky_sun_line(uint8_t* rdram, int part, float authored);
void lambo_track_patch_on_track_loaded(uint8_t* rdram);
uint32_t lambo_wdc_map_percent(uint8_t* rdram);
void lambo_wdc_on_track_loaded(uint8_t* rdram);
}

// One enum race_seam request in a0. An unknown request is ignored so a newer
// guest cannot run an arbitrary host path.
extern "C" void lambo_race_seam(uint8_t* rdram, recomp_context* ctx) {
    switch (static_cast<int32_t>(ctx->r4)) {
    case RACE_SEAM_SETUP_BEGIN:
        lambo_viewer_race_setup();
        lambo_field_prepare(rdram);
        break;
    case RACE_SEAM_FIELD_COUNT: lambo_field_count(rdram); break;
    case RACE_SEAM_TRACK_LOADED:
        lambo_track_patch_on_track_loaded(rdram);
        lambo_wdc_on_track_loaded(rdram);
        lambo_course_loaded(rdram);
        lambo_rain_invalidate();
        break;
    case RACE_SEAM_GRID_BEGIN: lambo_field_grid_begin(rdram); break;
    case RACE_SEAM_GRID_END: lambo_field_grid_end(rdram); break;
    case RACE_SEAM_CAMERA_DONE: lambo_rt_probe_sun_art(rdram); break;
    case RACE_SEAM_SCENE_RESET: lambo_mod_scene_reset(rdram, ctx); break;
    case RACE_SEAM_SKY_BEGIN: lambo_sky_panorama_start(rdram); break;
    case RACE_SEAM_SKY_END: lambo_sky_extend_panorama(rdram); break;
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

// Channel 1 to 4 in a0 and the current view in a1; the view to use in v0.
extern "C" void lambo_race_camera_view(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = static_cast<gpr>(lambo_camera_control_view(rdram, static_cast<int32_t>(ctx->r4),
                                                         static_cast<int32_t>(ctx->r5)));
}

// Channel 1 to 4 in a0 and one enum camera_orbit part in a1; its value in f0.
extern "C" void lambo_race_camera_orbit(uint8_t* rdram, recomp_context* ctx) {
    ctx->f0.fl = lambo_camera_control_orbit(rdram, static_cast<int32_t>(ctx->r4),
                                            static_cast<int32_t>(ctx->r5));
}

// Nonzero in v0 when the sky hides the sun.
extern "C" void lambo_is_sun_hidden(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = lambo_rain_active(rdram) != 0;
}

// A part of the line through the sun in a0 and the authored value in a1; the value
// to use in f0.
extern "C" void lambo_get_sun_line(uint8_t* rdram, recomp_context* ctx) {
    const auto part = static_cast<int32_t>(ctx->r4);
    const float seen = lambo_sky_sun_line(rdram, part, std::bit_cast<float>(static_cast<uint32_t>(ctx->r5)));
    ctx->f0.fl = part == 0 && lambo::course::mirrored.load(std::memory_order_relaxed) ? -seen : seen;
}

// The map scale of the loaded course in v0, in percent.
extern "C" void lambo_get_map_percent(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = static_cast<gpr>(static_cast<int32_t>(lambo_wdc_map_percent(rdram)));
}

// A digit in a0 and the game's address for its large picture in a1; the address
// to draw in v0. The game has pictures of 1 to 6 only.
extern "C" void lambo_get_digit_texture(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = static_cast<gpr>(static_cast<int32_t>(lambo_field_digit_texture(
        rdram, static_cast<int32_t>(ctx->r4), static_cast<uint32_t>(ctx->r5))));
}

// Fills the computer cars' models for a field the player resized. Nonzero in v0
// when it did, and the authored draw must not run.
extern "C" void lambo_race_roster(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = static_cast<gpr>(lambo_field_roster(rdram));
}

// Zero-based entrant in a0 and its authored start record in a1; the start
// record to use in v0.
extern "C" void lambo_race_grid_slot(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = static_cast<gpr>(lambo_field_start_record(rdram, static_cast<int32_t>(ctx->r4),
                                                        static_cast<int32_t>(ctx->r5)));
}
