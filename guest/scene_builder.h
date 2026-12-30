#ifndef LAMBO_GUEST_SCENE_BUILDER_H
#define LAMBO_GUEST_SCENE_BUILDER_H

/* USA guest bindings for the race scene builder at 0x80009AC0. What
 * other sources use too is in guest_globals.h.
 * Layouts, widths and evidence: docs/scene-builder-source.md. */

#include "display_commands.h"
#include "object_lists.h"
#include "race_world.h"

/* Distance-selected model: eight ascending thresholds, then eight lists. */
#define DETAIL_LEVELS 8
typedef struct {
    u16 thresholds[DETAIL_LEVELS];
    u32 lists[DETAIL_LEVELS];
} DetailModel;
_Static_assert(sizeof(DetailModel) == 0x30, "detail model");

/* One N64 fixed-point matrix seen as words and as halfwords. */
typedef union {
    s32 w[16];
    s16 h[32];
    u16 uh[32];
} SceneMatrix;
_Static_assert(sizeof(SceneMatrix) == 0x40, "matrix stride");

#define scene_matrix(index) ((SceneMatrix *)(SCENE_MATRICES + ((u32)(s32)(index) << 6)))
#define scene_light(index) ((SceneLights *)(SCENE_LIGHTS + (u32)(s32)(index) * (u32)sizeof(SceneLights)))

/* Native USA storage. */
#define detail_bias_by_players ((s16 *)0x80089048u)
#define visibility_radius(circuit, players) \
    F32_AT(0x80088fd0u + (u32)((s32)(circuit) * 20 + (s32)(players) * 4))
#define object_cull_distance (*(f32 *)0x8008d860u)
#define object_cull_facing (*(f64 *)0x8008d868u)
#define parent_scale ((f64 *)0x8008d870u)
#define object_scale ((f64 *)0x8008d888u)
#define distance_scale ((f64 *)0x8008d8a0u)
#define view_origin_back_x (*(f32 *)0x8008d8b8u)
#define view_origin_back_z (*(f32 *)0x8008d8bcu)
#define segment_cone (*(f64 *)0x8008d8c0u)
#define point_cone (*(f64 *)0x8008d8c8u)
#define candidate_segment scratch_vehicle
#define point_index block_index
#define detail_level (*(s16 *)0x80098710u)
#define detail_bias (*(s16 *)0x80098714u)
#define object_distance (*(s16 *)0x80098720u)
#define tile_left corner_a
#define tile_top corner_b
#define tile_right corner_c
#define tile_bottom corner_d
#define object_flags scratch
#define part_flags fourth_index
#define in_view fourth_index                    /* tests that the segment passed */
#define banner second_index
#define reflection_channel unsigned_index
#define scratch_x local_x
#define scratch_z local_z
#define display_list (*(u32 **)&display_list_cursor)
#define detail_model (*(DetailModel **)0x800a39d0u)
#define camera_segment (*(s16 *)0x800bf1ccu)
#define scratch_distance work
#define scratch_object_distance reach
#define scratch_facing cosine
#define light_lists_shared ((u32 *)0x80120990u)
#define light_lists_split ((u32 *)0x80120a90u)
/* Finish-line banners: pictures of 128 by 48 texels, each with 16 colours. */
#define START_BANNER 0x8015dc28u
#define START_BANNER_PALETTE 0x8015e830u
#define FINISH_BANNER 0x8015e858u
#define FINISH_BANNER_PALETTE 0x8015f460u
#define CHECK_BANNER 0x8015f488u
#define CHECK_BANNER_PALETTE 0x80160090u

/* Existing guest services. */
void draw_waving_cloth(u32, u32, s32, s32, s32, s32, s32, s32, s32, s32, s32);
void make_move_matrix(SceneMatrix *out, f32 x, f32 y, f32 z);
void make_turn_matrix(SceneMatrix *out, f32 degrees, f32 x, f32 y, f32 z);

#endif
