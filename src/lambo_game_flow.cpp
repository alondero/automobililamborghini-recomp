// Host side of the guest calls made by guest/game_flow.c and guest/mirror_view.c, the source
// replacement for the USA race frame state machine func_800030F8. All three
// run synchronously on the game thread and receive no guest pointer.
// Request order and failure behavior: docs/game-flow-source.md.
#include "lambo_guest_calls.h"
#include "lambo_native_ticks.h"
#include "lambo_rain.h"
#include "lambo_vfx.h"
#include "../guest/flow_seam.h"

void lambo_viewer_task_begin(uint8_t* rdram);

extern "C" {
unsigned int lambo_camera_fov_bits(unsigned int authored_bits, uint8_t* rdram, int view);
void lambo_course_view_begin(uint8_t* rdram);
void lambo_course_views_end(uint8_t* rdram);
void lambo_field_restart(uint8_t* rdram);
void lambo_mirror_frame(void);
void lambo_mirror_begin(uint8_t* rdram);
void lambo_mirror_end(uint8_t* rdram);
void lambo_rt_probe_task_begin(uint8_t* rdram);
void lambo_sky_backdrop_begin(uint8_t* rdram);
void lambo_sky_backdrop_end(uint8_t* rdram);
uint32_t lambo_sky_match_1p_guard(uint8_t* rdram, uint32_t authored);
void lambo_ws_quad_panel_bg_reset(uint8_t* rdram);
void lambo_ws_quad_panel_bg_stretch(uint8_t* rdram);
void lambo_ws_split_wide_begin(uint8_t* rdram);
}

// One enum flow_seam request in a0. An unknown request is ignored so a newer
// guest cannot run an arbitrary host path.
extern "C" void lambo_flow_seam(uint8_t* rdram, recomp_context* ctx) {
    switch (static_cast<int32_t>(ctx->r4)) {
    case FLOW_SEAM_TASK_BEGIN:
        lambo::ticks::picture(rdram);
        lambo_rt_probe_task_begin(rdram);
        lambo_rain_frame(rdram);
        lambo_vfx_frame(rdram);
        lambo_mirror_frame();
        lambo_viewer_task_begin(rdram);
        break;
    case FLOW_SEAM_SPLIT_WIDE_BEGIN: lambo_ws_split_wide_begin(rdram); break;
    case FLOW_SEAM_SKY_BEGIN:
        lambo_course_view_begin(rdram);
        lambo_sky_backdrop_begin(rdram);
        break;
    case FLOW_SEAM_VIEWS_END: lambo_course_views_end(rdram); break;
    case FLOW_SEAM_SKY_END: lambo_sky_backdrop_end(rdram); break;
    case FLOW_SEAM_CAMERA_OVERLAY:
        lambo_vfx_view(rdram);
        lambo_rain_camera(rdram);
        break;
    case FLOW_SEAM_PANEL_BEGIN: lambo_ws_quad_panel_bg_stretch(rdram); break;
    case FLOW_SEAM_PANEL_END: lambo_ws_quad_panel_bg_reset(rdram); break;
    case FLOW_SEAM_RACE_RESTART:
        lambo_field_restart(rdram);
        lambo_vfx_restart();
        break;
    case FLOW_SEAM_MIRROR_BEGIN: lambo_mirror_begin(rdram); break;
    case FLOW_SEAM_MIRROR_END: lambo_mirror_end(rdram); break;
    default: break;
    }
}

// Authored vertical field of view in degrees in f12 and the view, 1 to 4 or 0 for
// all of them, in a1; the value to use in f0.
extern "C" void lambo_flow_view_fov(uint8_t* rdram, recomp_context* ctx) {
    ctx->f0.u32l = lambo_camera_fov_bits(ctx->f12.u32l, rdram, static_cast<int32_t>(ctx->r5));
}

// Authored sky decision in a0, the decision to use in v0.
extern "C" void lambo_flow_sky_visible(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = static_cast<gpr>(static_cast<int32_t>(
        lambo_sky_match_1p_guard(rdram, static_cast<uint32_t>(ctx->r4))));
}
