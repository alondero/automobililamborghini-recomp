#ifndef LAMBO_GUEST_SCENE_BUILDER_H
#define LAMBO_GUEST_SCENE_BUILDER_H

/* USA guest bindings for the race scene builder at 0x80009AC0. What
 * other sources use too is in guest_globals.h. Layouts, widths and evidence: docs/scene-builder-source.md. A field
 * named field_XX or unknown_XX has a recovered width and offset only. */

#include "race_world.h"

/* Track segment record. The three display lists are road, walls and far
 * scenery; `points` indexes track_vertices. */
typedef struct {
    u8 unknown_00[4];
    u32 road;
    u32 walls;
    u32 scenery;
    s16 origin_x;
    s16 origin_z;
    u8 unknown_14[12];
    s16 points[16];
} TrackSegment;
_Static_assert(sizeof(TrackSegment) == 0x40, "segment stride");
_Static_assert(__builtin_offsetof(TrackSegment, points) == 0x20, "segment points");

/* Distance-selected model: eight ascending thresholds, then eight lists. */
typedef struct {
    u16 thresholds[8];
    u32 lists[8];
} DetailModel;
_Static_assert(sizeof(DetailModel) == 0x30, "detail model");

/* F3DEX Lights2 with the colour bytes this function copies. */
typedef struct {
    u8 ambient[3];
    u8 unknown_03;
    u8 ambient_copy[3];
    u8 unknown_07;
    u8 first[3];
    u8 unknown_0b;
    u8 first_copy[3];
    u8 unknown_0f;
    u8 first_direction[3];
    u8 unknown_13[5];
    u8 second[3];
    u8 unknown_1b;
    u8 second_copy[3];
    u8 unknown_1f;
    u8 second_direction[3];
    u8 unknown_23[5];
} SceneLights;
_Static_assert(sizeof(SceneLights) == 0x28, "lights stride");

/* One N64 fixed-point matrix seen as words and as halfwords. */
typedef union {
    s32 w[16];
    s16 h[32];
    u16 uh[32];
} SceneMatrix;
_Static_assert(sizeof(SceneMatrix) == 0x40, "matrix stride");

#define scene_matrix(index) ((SceneMatrix *)(0x800a6738u + ((u32)(s32)(index) << 6)))
#define scene_light(index) ((SceneLights *)(0x800a2fc0u + (u32)(s32)(index) * 0x28u))
/* The RSP takes segment-zero addresses: KSEG0 with the top bit removed. */
#define scene_physical(pointer) ((u32)(pointer) + 0x80000000u)

#define car_vertices MATRIX_BLOCK_TABLE

/* Native USA storage. */
#define detail_bias_by_players ((s16 *)0x80089048u)
#define visibility_radius ((f32 *)0x80088fd0u)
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
#define node_index part_index
#define point_index block_index
#define detail_level (*(s16 *)0x80098710u)
#define detail_bias (*(s16 *)0x80098714u)
#define object_distance (*(s16 *)0x80098720u)
#define tile_left corner_a
#define tile_top corner_b
#define tile_right corner_c
#define tile_bottom corner_d
#define object_flags scratch
#define scratch_x local_x
#define scratch_z local_z
#define display_list (*(u32 **)0x800a39ccu)
#define detail_model (*(DetailModel **)0x800a39d0u)
#define camera_segment (*(s16 *)0x800bf1ccu)
#define track_segments (*(TrackSegment **)0x800bf1d0u)
#define visibility_rows (*(s16 **)0x800ce678u)
#define scratch_distance work
#define scratch_object_distance reach
#define scratch_facing cosine
#define light_lists_shared ((u32 *)0x80120990u)
#define light_lists_split ((u32 *)0x80120a90u)
#define D_801275D8 0x801275d8u
#define D_80127DE0 0x80127de0u
#define D_8015DC28 0x8015dc28u
#define D_8015E830 0x8015e830u
#define D_8015E858 0x8015e858u
#define D_8015F460 0x8015f460u
#define D_8015F488 0x8015f488u
#define D_80160090 0x80160090u

/* Existing guest services. */
void func_80045BDC(u32, u32, s32, s32, s32, s32, s32, s32, s32, s32, s32);
void func_80075278(SceneMatrix *out, f32 x, f32 y, f32 z);
void func_80076024(SceneMatrix *out, f32 degrees, f32 x, f32 y, f32 z);

/* Host seams, one per former generated hook site. Each call is synchronous
 * on the game thread at the position documented in the source page. */
void lambo_scene_begin(void);
void lambo_scene_end(void);
void lambo_scene_object_begin(u32 object);
void lambo_scene_object_end(void);
s32 lambo_scene_object_distance(s32 distance);
void lambo_scene_visibility_begin(void);
void lambo_scene_road(u32 segment);
u32 lambo_scene_scenery(u32 authored);
s32 lambo_scene_row_entry(s32 authored, s32 slot);
u32 lambo_scene_row_more(u32 authored, s32 next_slot);
s32 lambo_scene_row_residual(u32 segment, u32 axis);
u32 lambo_scene_near_row(void);
u32 lambo_scene_drawn_slot(u32 count);
void lambo_scene_spray(u32 object);

#endif
