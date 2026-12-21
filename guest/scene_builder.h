#ifndef LAMBO_GUEST_SCENE_BUILDER_H
#define LAMBO_GUEST_SCENE_BUILDER_H

/* USA guest bindings for the race scene builder at 0x80009AC0. Everything
 * here compiles for the big-endian MIPS guest and is never cast over host
 * RDRAM. Layouts, widths and evidence: docs/scene-builder-source.md. A field
 * named field_XX or unknown_XX has a recovered width and offset only. */
typedef signed char s8;
typedef unsigned char u8;
typedef signed short s16;
typedef unsigned short u16;
typedef signed int s32;
typedef unsigned int u32;
typedef float f32;
typedef double f64;

/* Shared scene-object pool, relocated with the expanded race field
 * (0x800B69A8 -> 0x80910000). Cars, wheels, scenery and the track root are
 * all records of this pool; `next` links one viewport's draw order. */
typedef struct {
    u16 flags;
    s16 first_node;
    u8 unknown_04[2];
    s16 next;
    u32 model;
    s16 field_0c;
    s16 channel;
    s16 matrix_flags;
    u8 unknown_12[2];
    f32 position_x;
    f32 position_y;
    f32 position_z;
    u8 unknown_20[24];
    f32 field_38;
    f32 field_3c;
    f32 field_40;
    f32 field_44;
    f32 field_48;
    f32 field_4c;
    s16 angle_50;
    s16 angle_52;
    s16 angle_54;
    s16 matrix;
    s16 parent;
    u8 unknown_5a[54];
    s32 speed;
    u8 unknown_94[34];
    s16 light;
    s16 light_slot;
    u8 unknown_ba[2];
    f32 light_scale;
    s16 tile_s;
    s16 tile_t;
    s16 tile_width;
    s16 tile_height;
    u8 unknown_c8[68];
} SceneObject;
_Static_assert(sizeof(SceneObject) == 0x10c, "scene object stride");
_Static_assert(__builtin_offsetof(SceneObject, position_x) == 0x14, "position");
_Static_assert(__builtin_offsetof(SceneObject, field_38) == 0x38, "field_38");
_Static_assert(__builtin_offsetof(SceneObject, matrix) == 0x56, "matrix");
_Static_assert(__builtin_offsetof(SceneObject, speed) == 0x90, "speed");
_Static_assert(__builtin_offsetof(SceneObject, light) == 0xb6, "light");
_Static_assert(__builtin_offsetof(SceneObject, light_scale) == 0xbc, "light scale");
_Static_assert(__builtin_offsetof(SceneObject, tile_s) == 0xc0, "tile");

/* Draw-node pool, relocated 0x800B8910 -> 0x80918000. */
typedef struct {
    s16 owner;
    s16 next;
    u8 unknown_04[4];
    u32 model;
    u16 flags;
    u8 unknown_0e[6];
    s16 angle_14;
    s16 angle_16;
    s16 angle_18;
    s16 offset_x;
    s16 offset_y;
    s16 offset_z;
    u8 colour[4];
    u8 unknown_24[28];
} SceneNode;
_Static_assert(sizeof(SceneNode) == 0x40, "scene node stride");
_Static_assert(__builtin_offsetof(SceneNode, angle_14) == 0x14, "node angles");
_Static_assert(__builtin_offsetof(SceneNode, colour) == 0x20, "node colour");

/* Track segment record. The three display lists are road, walls and far
 * scenery; `points` indexes the auxiliary point table. */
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

typedef struct {
    s16 x;
    u8 unknown_02[2];
    s16 z;
    u8 unknown_06[10];
} TrackPoint;
_Static_assert(sizeof(TrackPoint) == 0x10, "point stride");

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

#define scene_object(index) ((SceneObject *)(0x80910000u + (u32)(s32)(index) * 0x10cu))
#define scene_node(index) ((SceneNode *)(0x80918000u + ((u32)(s32)(index) << 6)))
#define scene_matrix(index) ((SceneMatrix *)(0x800a6738u + ((u32)(s32)(index) << 6)))
#define scene_light(index) ((SceneLights *)(0x800a2fc0u + (u32)(s32)(index) * 0x28u))
/* The RSP takes segment-zero addresses: KSEG0 with the top bit removed. */
#define scene_physical(pointer) ((u32)(pointer) + 0x80000000u)

/* Relocated race-field tables (docs/race-fields.md). */
#define viewport_bodies ((s16 *)0x80901100u)
#define camera_field_2d28 ((u16 *)0x80900100u)
#define camera_x ((f32 *)0x80900600u)
#define camera_y ((f32 *)0x80900700u)
#define camera_z ((f32 *)0x80900800u)
#define camera_forward_z ((f32 *)0x80900c00u)
#define camera_forward_x ((f32 *)0x80900d00u)
#define racer_field_28(index) (*(s16 *)(0x80902028u + (u32)(index) * 0x84u))
#define car_vertices 0x80920000u

/* Native USA storage. */
#define detail_bias_by_players ((s16 *)0x80089048u)
#define visibility_radius ((f32 *)0x80088fd0u)
#define D_8008C184 (*(s16 *)0x8008c184u)
#define object_cull_distance (*(f32 *)0x8008d860u)
#define object_cull_facing (*(f64 *)0x8008d868u)
#define parent_scale ((f64 *)0x8008d870u)
#define object_scale ((f64 *)0x8008d888u)
#define distance_scale ((f64 *)0x8008d8a0u)
#define view_origin_back_x (*(f32 *)0x8008d8b8u)
#define view_origin_back_z (*(f32 *)0x8008d8bcu)
#define segment_cone (*(f64 *)0x8008d8c0u)
#define point_cone (*(f64 *)0x8008d8c8u)
#define track_header (*(u32 *)0x80098238u)
#define D_80098696 (*(u16 *)0x80098696u)
#define candidate_segment (*(s16 *)0x8009869cu)
#define node_index (*(s16 *)0x800986a0u)
#define point_index (*(s16 *)0x800986a8u)
#define matrix_count (*(s16 *)0x800986b8u)
#define D_800986D8 (*(s16 *)0x800986d8u)
#define D_800986E8 (*(s16 *)0x800986e8u)
#define D_800986F8 (*(s16 *)0x800986f8u)
#define D_8009870A (*(s16 *)0x8009870au)
#define detail_level (*(s16 *)0x80098710u)
#define detail_bias (*(s16 *)0x80098714u)
#define object_distance (*(s16 *)0x80098720u)
#define D_80098732 (*(s16 *)0x80098732u)
#define tile_left (*(s16 *)0x800987a0u)
#define tile_top (*(s16 *)0x800987e0u)
#define tile_right (*(s16 *)0x800987f0u)
#define tile_bottom (*(s16 *)0x80098818u)
#define object_flags (*(s16 *)0x80098830u)
#define scratch_x (*(f32 *)0x8009884cu)
#define scratch_z (*(f32 *)0x800988d8u)
#define delta_x (*(f32 *)0x800a2bb0u)
#define delta_y (*(f32 *)0x800a2bb4u)
#define delta_z (*(f32 *)0x800a2bb8u)
#define D_800A2CC0 0x800a2cc0u
#define camera_segments ((s16 *)0x800a2f28u)
#define cached_light (*(s16 *)0x800a2fa0u)
#define cached_light_scale (*(f32 *)0x800a2fa4u)
#define light_count (*(s16 *)0x800a2fbau)
#define display_list (*(u32 **)0x800a39ccu)
#define detail_model (*(DetailModel **)0x800a39d0u)
#define drawn_count (*(s16 *)0x800b6742u)
#define drawn_segments ((s16 *)0x800b6758u)
#define track_points (*(TrackPoint **)0x800bf1c0u)
#define camera_segment (*(s16 *)0x800bf1ccu)
#define track_segments (*(TrackSegment **)0x800bf1d0u)
#define visibility_rows (*(s16 **)0x800ce678u)
#define player_count (*(s16 *)0x800ce6a4u)
#define viewport (*(s16 *)0x800ce6a6u)
#define D_800CE6A8 (*(s16 *)0x800ce6a8u)
#define D_800CE6B0 (*(s16 *)0x800ce6b0u)
#define race_mode (*(s16 *)0x800ce6b4u)
#define D_800CE78C (*(s16 *)0x800ce78cu)
#define scratch_distance (*(f32 *)0x800ce790u)
#define race_circuit (*(s16 *)0x800ce794u)
#define scratch_object_distance (*(f32 *)0x800ce7a0u)
#define fixed_sin_high (*(s16 *)0x800ce7aeu)
#define fixed_cos_high (*(s16 *)0x800ce7b2u)
#define fixed_sin_low (*(u16 *)0x800ce7b6u)
#define fixed_cos_low (*(u16 *)0x800ce7bau)
#define scratch_facing (*(f32 *)0x800ce7c8u)
#define fixed_value (*(s32 *)0x800ce7e0u)
#define fixed_negative_high (*(s16 *)0x800ce7f4u)
#define fixed_negative_low (*(u16 *)0x800ce800u)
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
void func_80075278(SceneMatrix *matrix, f32 x, f32 y, f32 z);
f32 func_80075720(f32 value);
void func_80076024(SceneMatrix *matrix, f32 angle, f32 x, f32 y, f32 z);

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
