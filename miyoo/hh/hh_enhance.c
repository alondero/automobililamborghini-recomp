/* hh_enhance.c: what the readable game sources (guest/) ask of their host, on the Miyoo.
 *
 * guest/ replaces the same ROM functions here as on desktop. It leaves every enhancement to the host, through the calls
 * below (listed in src/lambo_guest_calls.h; the desktop's answers are in src/lambo_*_seams.cpp). This port has three of
 * them: more cars (hh_racefield.c), a longer draw distance (hh_drawdist.c) and the in-between pictures (hh_interp.c).
 * Every other call gets the answer that leaves the game as it was.
 *
 * Arguments are in a0 to a3 (f12 for a float), results in v0 (f0). All calls come from the game thread. */
#include <stdlib.h>
#include "recomp.h"
#include "lambo_guest_calls.h"
#include "hh_drawdist.h"
#include "hh_enhance.h"
#include "hh_interp.h"
#include "hh_racefield.h"
#include "hh_xram.h"
#include "savestate.h"
#include "../../guest/flow_seam.h"
#include "../../guest/race_seam.h"

#define SEAM(name) void name(uint8_t *rdram, recomp_context *ctx)
#define UNUSED_SEAM(name) SEAM(name) { (void)rdram; (void)ctx; }
#define ANSWER(name, value) SEAM(name) { (void)rdram; ctx->r2 = (gpr)(value); }
#define SAME_FLOAT(name) SEAM(name) { (void)rdram; ctx->f0.u32l = ctx->f12.u32l; }

/* ---- settings -------------------------------------------------------------------------------------------------- */
static int loaded SAVESTATE_EXCLUDE, fps60 SAVESTATE_EXCLUDE;
static float draw_distance SAVESTATE_EXCLUDE;

void hh_enhance_reload(void)
{
    const char *e = getenv("LAMBO_FPS60");
    fps60 = e != NULL && e[0] == '1';
    draw_distance = hh_drawdist_setting(getenv("LAMBO_DRAW_DISTANCE"));
    loaded = 1;
}

int hh_enhance_fps60(void)
{
    if (!loaded)
        hh_enhance_reload();
    return fps60;
}

/* ---- more cars ------------------------------------------------------------------------------------------------- */
SEAM(lambo_race_seam)
{
    (void)rdram;
    switch ((int32_t)ctx->r4) {
    case RACE_SEAM_SETUP_BEGIN: hh_field_prepare(); break;
    case RACE_SEAM_FIELD_COUNT: hh_field_count(hh_field_setting(getenv("LAMBO_RACE_CARS"))); break;
    case RACE_SEAM_GRID_BEGIN: hh_field_grid_begin(); break;
    case RACE_SEAM_GRID_END: hh_field_grid_end(); break;
    default: break;
    }
}
ANSWER(lambo_race_roster, hh_field_roster())
ANSWER(lambo_race_grid_slot, hh_field_start_record((int32_t)ctx->r4, (int32_t)ctx->r5))
ANSWER(lambo_get_digit_texture, hh_field_digit_texture((int32_t)ctx->r4, ctx->r5))
SEAM(lambo_flow_seam)
{
    (void)rdram;
    if ((int32_t)ctx->r4 == FLOW_SEAM_RACE_RESTART)
        hh_field_restart();
}

/* ---- draw distance --------------------------------------------------------------------------------------------- */
SEAM(lambo_scene_visibility_begin)
{
    (void)rdram; (void)ctx;
    if (!loaded)
        hh_enhance_reload();
    hh_drawdist_begin(draw_distance);
    hh_drawdist_far_plane(draw_distance);
}
ANSWER(lambo_scene_row_entry, hh_drawdist_row_entry((int32_t)ctx->r4, (int32_t)ctx->r5))
ANSWER(lambo_scene_row_more, hh_drawdist_row_more((int32_t)ctx->r4, (int32_t)ctx->r5))
ANSWER(lambo_scene_drawn_slot, hh_drawdist_drawn_slot(ctx->r4))
ANSWER(lambo_scene_scenery, ctx->r4)
ANSWER(lambo_scene_object_distance, ctx->r4)
ANSWER(lambo_scene_row_residual, 0)
ANSWER(lambo_scene_near_row, 0)

/* ---- in-between pictures: whose matrices are these? ------------------------------------------------------------- */
#define LIST_CURSOR    0x800A39CCu
#define VIEWPORT       0x800CE6A6u
#define VEHICLES       0x80910000u /* 0x10C bytes each, +0 the flags (guest/scene_builder.h SceneObject) */
#define VEHICLE_SIZE   0x10Cu
#define TRACK_ROOT     0x200u
#define SKY_EMITTER    0x8000F6D8u
#define CAMERA_X       0x80900600u
#define CAMERA_Z       0x80900800u
#define CAMERA_AHEAD_Z 0x80900C00u
#define CAMERA_AHEAD_X 0x80900D00u
#define CUT_DISTANCE   1200.0f     /* a car is 435 long; in 1/30 s */
#define CUT_COSINE     0.9f        /* 26 degrees in 1/30 s */

static int tagged_now;                /* the list being built has tags */
static uint32_t tagged_list[2];       /* of the two task slots' lists, those that have */
static float camera[4][4] SAVESTATE_EXCLUDE; /* by viewport: the last picture's x, z and direction */

static uint32_t viewport(void) { return hh_rd16(VIEWPORT) & 3u; }

static void tag(uint32_t group)
{
    const uint32_t at = hh_rd32(LIST_CURSOR);
    hh_wr32(at, HH_INTERP_COMMAND);
    hh_wr32(at + 4, HH_INTERP_TAG | group);
    hh_wr32(LIST_CURSOR, at + 8);
}

static float number(uint32_t a)
{
    union { uint32_t u; float f; } v;
    v.u = hh_rd32(a);
    return v.f;
}

/* A new view, a respawn or a new race: halfway between the two cameras is nowhere. */
static int camera_cut(void)
{
    const uint32_t at = (hh_rd16(VIEWPORT) & 7u) * 4;
    const float x = number(CAMERA_X + at), z = number(CAMERA_Z + at);
    const float ahead_x = number(CAMERA_AHEAD_X + at), ahead_z = number(CAMERA_AHEAD_Z + at);
    float *last = camera[viewport()];
    const float dx = x - last[0], dz = z - last[1], turn = ahead_x * last[2] + ahead_z * last[3];
    last[0] = x; last[1] = z; last[2] = ahead_x; last[3] = ahead_z;
    return !(dx * dx + dz * dz < CUT_DISTANCE * CUT_DISTANCE && turn > CUT_COSINE);
}

/* The sky is a view's first drawing, with the camera already placed. */
SEAM(lambo_emitter_begin)
{
    (void)rdram;
    if (ctx->r4 != SKY_EMITTER || !hh_enhance_fps60())
        return;
    tagged_now = 1;
    if (camera_cut())
        tag(HH_INTERP_CUT);
    tag(HH_INTERP_SKY(viewport()));
}
SEAM(lambo_emitter_end)
{
    (void)rdram;
    if (ctx->r4 == SKY_EMITTER && tagged_now)
        tag(HH_INTERP_NONE);
}
/* The menus use the scene builder too, without a sky: their lists stay untagged, as do three and four player races. The track's own segments do not move
 * and come in the order they are seen, so they are not matched. */
SEAM(lambo_scene_object_begin)
{
    const uint32_t object = ctx->r4 & 0xFFFFu;
    (void)rdram;
    if (!tagged_now)
        return;
    tag(object < 64 && !(hh_rd16(VEHICLES + object * VEHICLE_SIZE) & TRACK_ROOT) ? HH_INTERP_OBJECT(viewport(), object)
                                                                                 : HH_INTERP_NONE);
}
SEAM(lambo_scene_end)
{
    (void)rdram; (void)ctx;
    if (tagged_now)
        tag(HH_INTERP_NONE);
}
/* a0: the RSP task, whose display list's address is at +0x30 */
SEAM(lambo_task_publish)
{
    const uint32_t list = hh_rd32(ctx->r4 + 0x30);
    const int slot = tagged_list[1] == list;
    (void)rdram;
    if (tagged_now) {
        if (tagged_list[0] != list && !slot) {
            tagged_list[0] = tagged_list[1];
            tagged_list[1] = list;
        }
    } else if (tagged_list[0] == list || slot) {
        tagged_list[slot] = 0;
    }
    tagged_now = 0;
}
int hh_enhance_list_tagged(uint32_t list)
{
    list |= 0x80000000u;
    return tagged_list[0] == list || tagged_list[1] == list;
}

/* ---- the main game thread -------------------------------------------------------------------------------------- */
/* Loading the race (state 7) overwrites menu assets that up to two queued frames still use. The N64 draws them before
 * the slow cartridge read lands; here the update is skipped until the frame counter drains. */
ANSWER(lambo_frame_begin, (int16_t)hh_rd16(0x800CE6ACu) == 7 && (int16_t)hh_rd16(0x80098270u) > 0)
/* The boot thread's loop polls two queues. On the N64 an interrupt cuts in; threads here switch only at a wait. */
SEAM(lambo_main_loop_wait)
{
    extern void hh_lambo_main_loop_idle(void);
    (void)rdram; (void)ctx;
    hh_lambo_main_loop_idle();
}

/* ---- the game as it was ----------------------------------------------------------------------------------------- */
SAME_FLOAT(lambo_flow_fov)
SAME_FLOAT(lambo_race_camera_distance)
SAME_FLOAT(lambo_race_camera_height)
ANSWER(lambo_flow_sky_visible, ctx->r4)
ANSWER(lambo_get_automatic_pit_stops, 0)
ANSWER(lambo_get_extra_vehicles, 0)
ANSWER(lambo_get_reverse_tracks, 0)
ANSWER(lambo_get_map_percent, 100)
ANSWER(lambo_ai_maneuver_cap_query, 100)
ANSWER(lambo_is_sun_hidden, 0)
ANSWER(lambo_is_countdown_frozen, 0)
ANSWER(lambo_is_race_clock_frozen, 0)
ANSWER(lambo_hud_blue_bar_removed, 0)
ANSWER(lambo_engine_sound, 0)
ANSWER(lambo_option_value, 0)
ANSWER(lambo_option_available, 0)
SEAM(lambo_get_menu_stick_sensitivity) { (void)rdram; ctx->f0.d = 1.0; }
/* a1 0 and 1: digital pedals; 2: the steering's own dead zone (4) and none of the port's shaping; 3 is then not asked */
ANSWER(lambo_vehicle_input, ctx->r5 == 2 ? 4 : 0)
UNUSED_SEAM(lambo_vehicle_observe)
UNUSED_SEAM(lambo_scene_begin)
UNUSED_SEAM(lambo_scene_object_end)
UNUSED_SEAM(lambo_scene_road)
UNUSED_SEAM(lambo_scene_spray)
UNUSED_SEAM(lambo_hud_anchor)
UNUSED_SEAM(lambo_option_step)
UNUSED_SEAM(lambo_name_seed)
UNUSED_SEAM(lambo_name_save)
UNUSED_SEAM(lambo_name_restore)
UNUSED_SEAM(lambo_car_card)
UNUSED_SEAM(lambo_frame_end)
UNUSED_SEAM(lambo_mod_boot)
UNUSED_SEAM(lambo_pads_read)
UNUSED_SEAM(lambo_engine_sound_reset)
UNUSED_SEAM(lambo_course_step)
UNUSED_SEAM(lambo_wdc_draw_name)
