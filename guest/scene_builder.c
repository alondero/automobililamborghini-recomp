#include "scene_builder.h"

/* Recovered USA race scene builder, runtime 0x80009AC0..0x8000E468
 * (ROM 0xA6C0..0xF068). It runs on the game thread once per viewport and
 * walks one linked list of scene objects. For each object it decides
 * visibility, selects lights and matrices, emits F3DEX commands through the
 * shared display-list cursor, and, for the track root, walks the camera
 * segment's visibility row. The original keeps its working values in fixed
 * globals; every such store is preserved because later code reads them.
 * Evidence, layouts and the host seams: docs/scene-builder-source.md. */

#define ALWAYS_INLINE static inline __attribute__((always_inline))

/* Append one command. The cursor moves before the second word is evaluated,
 * exactly as in the original statement order. */
#define GFX(word0, word1) do { \
        u32 *command_ = display_list; \
        display_list = command_ + 2; \
        command_[0] = (u32)(word0); \
        command_[1] = (u32)(word1); \
    } while (0)

#define G_MTX_LOAD_PUSH 0x01020040u
#define G_MTX_MULTIPLY 0x01000040u
#define G_MTX_PUSH 0x01040040u
#define G_DISPLAY_LIST 0x06000000u
#define G_POP_MATRIX 0xbd000000u

/* The original converts a scaled light byte through the compiler's
 * float-to-unsigned sequence: truncate toward zero, use the upper half-range
 * for values from 2^31, and yield all ones for a negative word or a value
 * that cannot be represented. */
ALWAYS_INLINE u8 light_byte(f32 value) {
    s32 word;
    if ((value != value) || !(value < 4294967296.0f) || (value < -2147483648.0f)) {
        word = -1;
    } else if (value < 2147483648.0f) {
        word = (s32)value;
        if (word < 0) {
            word = -1;
        }
    } else {
        word = (s32)(value - 2147483648.0f) | (s32)0x80000000u;
    }
    return (u8)word;
}

ALWAYS_INLINE void hide(s16 object, s16 *hidden) {
    scene_object(object)->matrix = (s16)0xffff;
    *hidden = 1;
}

/* Split a 16.16 sine/cosine pair into the halves a fixed-point matrix
 * stores separately. */
ALWAYS_INLINE void split_rotation(f32 sine, f32 cosine) {
    fixed_value = (s32)(sine * 65536.0f);
    fixed_sin_high = (s16)(fixed_value >> 16);
    fixed_sin_low = (u16)fixed_value;
    fixed_value = -fixed_value;
    fixed_negative_high = (s16)(fixed_value >> 16);
    fixed_negative_low = (u16)fixed_value;
    fixed_value = (s32)(cosine * 65536.0f);
    fixed_cos_high = (s16)(fixed_value >> 16);
    fixed_cos_low = (u16)fixed_value;
}

/* The three axis rotations below are written by hand in the original instead
 * of calling the matrix service. Store order and the re-read of each value
 * just stored are kept. */
ALWAYS_INLINE void clear_rotation_words(SceneMatrix *matrix, s32 include_row_two) {
    s32 value;
    matrix->w[15] = 0;
    value = matrix->w[15];
    matrix->w[14] = value;
    matrix->w[13] = value;
    matrix->w[12] = value;
    matrix->w[11] = value;
    matrix->w[9] = value;
    if (include_row_two) {
        matrix->w[10] = value;
        matrix->w[8] = value;
    }
    matrix->w[6] = 0;
    value = matrix->w[6];
    matrix->w[4] = value;
    matrix->w[3] = value;
    matrix->w[1] = value;
}

ALWAYS_INLINE void rotation_about_z(SceneMatrix *matrix) {
    clear_rotation_words(matrix, 0);
    matrix->w[5] = 0x10000;
    matrix->w[7] = 1;
    matrix->h[5] = fixed_cos_high;
    matrix->h[0] = matrix->h[5];
    matrix->h[1] = fixed_sin_high;
    matrix->h[4] = fixed_negative_high;
    matrix->uh[21] = fixed_cos_low;
    matrix->uh[16] = matrix->uh[21];
    matrix->uh[17] = fixed_sin_low;
    matrix->uh[20] = fixed_negative_low;
}

ALWAYS_INLINE void rotation_unit_words(SceneMatrix *matrix) {
    clear_rotation_words(matrix, 1);
    matrix->w[0] = 0x10000;
    matrix->w[5] = matrix->w[0];
    matrix->w[2] = 1;
    matrix->w[7] = matrix->w[2];
}

ALWAYS_INLINE void rotation_about_x(SceneMatrix *matrix) {
    rotation_unit_words(matrix);
    matrix->h[10] = fixed_cos_high;
    matrix->h[5] = matrix->h[10];
    matrix->h[6] = fixed_sin_high;
    matrix->h[9] = fixed_negative_high;
    matrix->uh[26] = fixed_cos_low;
    matrix->uh[21] = matrix->uh[26];
    matrix->uh[22] = fixed_sin_low;
    matrix->uh[25] = fixed_negative_low;
}

ALWAYS_INLINE void rotation_about_y(SceneMatrix *matrix) {
    rotation_unit_words(matrix);
    matrix->h[10] = fixed_cos_high;
    matrix->h[0] = matrix->h[10];
    matrix->h[8] = fixed_sin_high;
    matrix->h[2] = fixed_negative_high;
    matrix->uh[26] = fixed_cos_low;
    matrix->uh[16] = matrix->uh[26];
    matrix->uh[24] = fixed_sin_low;
    matrix->uh[18] = fixed_negative_low;
}

ALWAYS_INLINE void use_next_matrix(u32 command) {
    GFX(command, scene_physical(scene_matrix(matrix_count)));
    matrix_count += 1;
}

/* Copy one track light set into the next per-frame slot, scaling the two
 * directional colours by the object's light scale. */
ALWAYS_INLINE void load_lights(const SceneLights *source) {
    u8 value;
    if ((f64)cached_light_scale == 1.0) {
        value = source->first[0];
        scene_light(light_count)->first_copy[0] = value;
        scene_light(light_count)->first[0] = value;
        value = source->first[1];
        scene_light(light_count)->first_copy[1] = value;
        scene_light(light_count)->first[1] = value;
        value = source->first[2];
        scene_light(light_count)->first_copy[2] = value;
        scene_light(light_count)->first[2] = value;
        value = source->second[0];
        scene_light(light_count)->second_copy[0] = value;
        scene_light(light_count)->second[0] = value;
        value = source->second[1];
        scene_light(light_count)->second_copy[1] = value;
        scene_light(light_count)->second[1] = value;
        value = source->second[2];
        scene_light(light_count)->second_copy[2] = value;
        scene_light(light_count)->second[2] = value;
    } else {
        value = light_byte((f32)source->first[0] * cached_light_scale);
        scene_light(light_count)->first_copy[0] = value;
        scene_light(light_count)->first[0] = value;
        value = light_byte((f32)source->first[1] * cached_light_scale);
        scene_light(light_count)->first_copy[1] = value;
        scene_light(light_count)->first[1] = value;
        value = light_byte((f32)source->first[2] * cached_light_scale);
        scene_light(light_count)->first_copy[2] = value;
        scene_light(light_count)->first[2] = value;
        value = light_byte((f32)source->second[0] * cached_light_scale);
        scene_light(light_count)->second_copy[0] = value;
        scene_light(light_count)->second[0] = value;
        value = light_byte((f32)source->second[1] * cached_light_scale);
        scene_light(light_count)->second_copy[1] = value;
        scene_light(light_count)->second[1] = value;
        value = light_byte((f32)source->second[2] * cached_light_scale);
        scene_light(light_count)->second_copy[2] = value;
        scene_light(light_count)->second[2] = value;
    }
    value = source->ambient[0];
    scene_light(light_count)->ambient_copy[0] = value;
    scene_light(light_count)->ambient[0] = value;
    value = source->ambient[1];
    scene_light(light_count)->ambient_copy[1] = value;
    scene_light(light_count)->ambient[1] = value;
    value = source->ambient[2];
    scene_light(light_count)->ambient_copy[2] = value;
    scene_light(light_count)->ambient[2] = value;
    scene_light(light_count)->first_direction[0] = source->first_direction[0];
    scene_light(light_count)->first_direction[1] = source->first_direction[1];
    scene_light(light_count)->first_direction[2] = source->first_direction[2];
    scene_light(light_count)->second_direction[0] = source->second_direction[0];
    scene_light(light_count)->second_direction[1] = source->second_direction[1];
    scene_light(light_count)->second_direction[2] = source->second_direction[2];
}

/* Load a 16x16 4-bit intensity-alpha block, then a 64x64 4-bit
 * colour-indexed tile. Each image operand is evaluated at its own command. */
#define LOAD_TEXTURES(small, large) do { \
        GFX(0xfd100000u, small); \
        GFX(0xe8000000u, 0); \
        GFX(0xf5000100u, 0x07000000u); \
        GFX(0xe6000000u, 0); \
        GFX(0xf0000000u, 0x0703c000u); \
        GFX(0xe7000000u, 0); \
        GFX(0xfd500000u, large); \
        GFX(0xf5500000u, 0x07018060u); \
        GFX(0xe6000000u, 0); \
        GFX(0xf3000000u, 0x073ff200u); \
        GFX(0xe7000000u, 0); \
        GFX(0xf5400800u, 0x00018060u); \
        GFX(0xf2000000u, 0x000fc0fcu); \
    } while (0)

ALWAYS_INLINE void draw_segment(TrackSegment *segment) {
    func_80075278(scene_matrix(matrix_count), (f32)segment->origin_x, 0.0f, (f32)segment->origin_z);
}

ALWAYS_INLINE f32 visible_radius(void) {
    return *(f32 *)((u32)visibility_radius + (u32)((race_circuit * 0x14) + (player_count * 4)));
}

__attribute__((section(".recomp_patch")))
void func_8000A6C0(s16 object) {
    f32 view_x;
    f32 view_z;
    s16 hidden;
    s16 root;
    s16 right;
    s16 left;
    const SceneLights *lights;

    lambo_scene_begin();
    if (object != -1) {
        do {
            lambo_scene_object_begin((u16)object);
            object_flags = (s16)scene_object(object)->flags;
            if (object_flags & 0x44) {
                root = scene_object(object)->parent;
            } else {
                root = object;
            }
            detail_bias = detail_bias_by_players[player_count];
            if ((D_800CE6B0 != -1) && (viewport_bodies[viewport] != root)) {
                detail_bias += 1;
            }

            /* Stage 1: reject objects behind or far from this viewport. */
            if (!(object_flags & 0x444)) {
                if ((viewport_bodies[viewport] == object) && ((s32)camera_field_2d28[viewport] < 0x65)) {
                    hide(object, &hidden);
                } else {
                    view_x = camera_x[viewport] - (camera_forward_x[viewport] * 1000.0f);
                    view_z = camera_z[viewport] - (camera_forward_z[viewport] * 1000.0f);
                    delta_x = scene_object(object)->position_x - view_x;
                    delta_z = scene_object(object)->position_z - view_z;
                    scratch_object_distance = func_80075720((delta_x * delta_x) + (delta_z * delta_z));
                    scratch_facing = ((camera_forward_z[viewport] * delta_z) + (delta_x * camera_forward_x[viewport])) / scratch_object_distance;
                    if ((object_cull_distance < scratch_object_distance) || ((f64)scratch_facing < object_cull_facing)) {
                        hide(object, &hidden);
                    } else {
                        hidden = 0;
                    }
                }
            } else if (object_flags & 0x44) {
                D_800986E8 = scene_object(scene_object(object)->parent)->matrix;
                if (D_800986E8 < 0) {
                    hide(object, &hidden);
                } else {
                    hidden = 0;
                }
            } else {
                hidden = 0;
            }

            if ((object_flags & 3) && (hidden == 0)) {
                /* Stage 2: lights. A change of light set or scale costs a new
                 * slot; children reuse the slot their root recorded. */
                if ((scene_object(root)->light != cached_light) || (scene_object(root)->light_scale != cached_light_scale)) {
                    cached_light = scene_object(root)->light;
                    cached_light_scale = scene_object(root)->light_scale;
                    if (root == object) {
                        lights = *(const SceneLights **)(track_header + (u32)(cached_light * 0x1c) + 0x1d4u);
                        load_lights(lights);
                        if (player_count < 3) {
                            GFX(G_DISPLAY_LIST, light_lists_shared[light_count]);
                        } else {
                            GFX(G_DISPLAY_LIST, light_lists_split[light_count]);
                        }
                        scene_object(object)->light_slot = light_count;
                        light_count += 1;
                    } else if (player_count < 3) {
                        GFX(G_DISPLAY_LIST, light_lists_shared[scene_object(root)->light_slot]);
                    } else {
                        GFX(G_DISPLAY_LIST, light_lists_split[scene_object(root)->light_slot]);
                    }
                }

                /* Stage 3: model matrices. Flag 4 reuses the parent's four
                 * matrices; otherwise build translation and three rotations. */
                if (object_flags & 4) {
                    scene_object(object)->matrix = D_800986E8;
                    GFX(G_MTX_LOAD_PUSH, scene_physical(scene_matrix(D_800986E8)));
                    D_800986E8 += 1;
                    GFX(G_MTX_MULTIPLY, scene_physical(D_800A2CC0));
                    GFX(G_MTX_MULTIPLY, scene_physical(scene_matrix(D_800986E8)));
                    D_800986E8 += 1;
                    GFX(G_MTX_MULTIPLY, scene_physical(scene_matrix(D_800986E8)));
                    D_800986E8 += 1;
                    GFX(G_MTX_MULTIPLY, scene_physical(scene_matrix(D_800986E8)));
                    D_800986E8 += 1;
                } else {
                    scene_object(object)->matrix = matrix_count;
                    D_800986E8 = scene_object(object)->parent;
                    if (D_800986E8 != -1) {
                        SceneObject *parent = scene_object(D_800986E8);
                        func_80075278(scene_matrix(matrix_count),
                            (f32)((f64)parent->position_x * parent_scale[0]),
                            (f32)((f64)parent->position_y * parent_scale[1]),
                            (f32)((f64)parent->position_z * parent_scale[2]));
                    } else {
                        SceneObject *self = scene_object(object);
                        func_80075278(scene_matrix(matrix_count),
                            (f32)((f64)self->position_x * object_scale[0]),
                            (f32)((f64)self->position_y * object_scale[1]),
                            (f32)((f64)self->position_z * object_scale[2]));
                    }
                    use_next_matrix(G_MTX_LOAD_PUSH);
                    GFX(G_MTX_MULTIPLY, scene_physical(D_800A2CC0));
                    if (scene_object(object)->matrix_flags & 0x20) {
                        split_rotation(scene_object(object)->field_48, scene_object(object)->field_4c);
                        rotation_about_z(scene_matrix(matrix_count));
                    } else {
                        func_80076024(scene_matrix(matrix_count), (f32)(scene_object(object)->angle_54 >> 6), 0.0f, 0.0f, 1.0f);
                    }
                    use_next_matrix(G_MTX_MULTIPLY);
                    if (scene_object(object)->matrix_flags & 8) {
                        split_rotation(scene_object(object)->field_38, scene_object(object)->field_3c);
                        rotation_about_x(scene_matrix(matrix_count));
                    } else {
                        func_80076024(scene_matrix(matrix_count), (f32)(scene_object(object)->angle_52 >> 6), 1.0f, 0.0f, 0.0f);
                    }
                    use_next_matrix(G_MTX_MULTIPLY);
                    if (scene_object(object)->matrix_flags & 0x10) {
                        split_rotation(scene_object(object)->field_40, scene_object(object)->field_44);
                        rotation_about_y(scene_matrix(matrix_count));
                    } else {
                        func_80076024(scene_matrix(matrix_count), (f32)(scene_object(object)->angle_50 >> 6), 0.0f, 1.0f, 0.0f);
                    }
                    use_next_matrix(G_MTX_MULTIPLY);
                }

                if (object_flags & 0x40) {
                    if (((D_800CE6B0 == -1) || (player_count < 3) || (scene_object(object)->parent == D_800CE6A8)) && (hidden == 0)) {
                        GFX(0xb6000000u, 0x00020200u);
                        GFX(0x04003cefu, (u32)(scene_object(object)->field_0c << 9) + (u32)(D_8008C184 << 8) + car_vertices);
                    } else {
                        scene_object(object)->matrix = (s16)0xffff;
                        hidden += 1;
                    }
                }

                /* Stage 4: scaled distance from the viewport, which selects
                 * every distance-dependent model below. */
                if (object_flags & 0x44) {
                    D_800986E8 = scene_object(object)->parent;
                } else {
                    D_800986E8 = object;
                }
                delta_x = (f32)((f64)(scene_object(D_800986E8)->position_x - camera_x[viewport]) * distance_scale[0]);
                delta_y = (f32)((f64)(scene_object(D_800986E8)->position_y - camera_y[viewport]) * distance_scale[1]);
                delta_z = (f32)((f64)(scene_object(D_800986E8)->position_z - camera_z[viewport]) * distance_scale[2]);
                object_distance = (s16)(s32)func_80075720((delta_x * delta_x) + (delta_y * delta_y) + (delta_z * delta_z));
                if (player_count >= 3) {
                    object_distance = (s16)(s32)((f64)object_distance * 1.5);
                }
                object_distance = (s16)lambo_scene_object_distance(object_distance);

                /* Stage 5: the object's own model. */
                if ((object_flags & 8) && (hidden == 0)) {
                    detail_model = (DetailModel *)scene_object(object)->model;
                    if (object_distance < (s32)detail_model->thresholds[7]) {
                        detail_level = 0;
                        do {
                            if (object_distance < (s32)detail_model->thresholds[detail_level]) {
                                break;
                            }
                            detail_level += 1;
                        } while (detail_level < 8);
                        detail_level += detail_bias;
                        if (detail_level >= 8) {
                            detail_level = 7;
                        }
                        GFX(G_DISPLAY_LIST, detail_model->lists[detail_level]);
                    } else {
                        scene_object(object)->matrix = (s16)0xffff;
                        hidden += 1;
                        detail_level = -1;
                    }
                } else {
                    detail_level = -1;
                    if (((object_distance < 0x96) || (object_flags & 0x400)) && !(object_flags & 0x200) && (hidden == 0)) {
                        if (!(object_flags & 0x800)) {
                            GFX(G_DISPLAY_LIST, scene_object(object)->model);
                        } else {
                            if (scene_object(object)->speed != 0) {
                                D_800986F8 = 2;
                            } else if (race_mode != 1) {
                                if (D_80098732 >= D_800CE78C) {
                                    D_800986F8 = 1;
                                } else {
                                    D_800986F8 = 0;
                                }
                            } else if (D_80098732 < 2) {
                                D_800986F8 = 0;
                            } else if (D_80098732 < D_800CE78C) {
                                D_800986F8 = 2;
                            } else {
                                D_800986F8 = 1;
                            }
                            if (D_800986F8 == 0) {
                                func_80045BDC(D_8015DC28, D_8015E830, 9, 4, 0x100, 0x40, 0x80, 0x30, 0x10, 0x10, 1);
                            } else if (D_800986F8 == 1) {
                                func_80045BDC(D_8015E858, D_8015F460, 9, 4, 0x100, 0x40, 0x80, 0x30, 0x10, 0x10, 1);
                            } else if (D_800986F8 == 2) {
                                func_80045BDC(D_8015F488, D_80160090, 9, 4, 0x100, 0x40, 0x80, 0x30, 0x10, 0x10, 1);
                            }
                        }
                    } else {
                        scene_object(object)->matrix = (s16)0xffff;
                        hidden += 1;
                    }
                }

                /* Stage 6: textures and tile window for flagged objects. */
                if (object_flags & 0x20) {
                    D_80098696 = (u16)scene_object(scene_object(object)->parent)->channel;
                    if (!((s32)D_80098696 < 5)) {
                        D_80098696 = (u16)(D_80098696 - 4);
                    }
                    if (D_800CE6B0 < 0) {
                        LOAD_TEXTURES(D_80127DE0, D_801275D8);
                    } else {
                        LOAD_TEXTURES(*(u32 *)(track_header + (u32)(racer_field_28(D_80098696) * 4) + 0x24cu),
                            *(u32 *)(track_header + (u32)(racer_field_28(D_80098696) * 4) + 0x244u));
                    }
                }
                if (object_flags & 0x30) {
                    tile_left = scene_object(object)->tile_s;
                    tile_top = scene_object(object)->tile_t;
                    tile_right = (s16)(scene_object(object)->tile_width + tile_left);
                    tile_bottom = (s16)(scene_object(object)->tile_height + tile_top);
                    GFX((u32)((tile_left & 0xfff) << 12) | 0xf2000000u | (u32)(tile_top & 0xfff),
                        (u32)((tile_right & 0xfff) << 12) | (u32)(tile_bottom & 0xfff));
                }

                /* Stage 7: the track root draws the camera's segment, then
                 * each segment in that segment's visibility row that passes
                 * the radius and view-cone tests. */
                if (object_flags & 0x200) {
                    TrackSegment *segment;
                    lambo_scene_visibility_begin();
                    camera_segment = camera_segments[viewport];
                    drawn_segments[drawn_count] = camera_segment;
                    drawn_count += 1;
                    track_segments = (TrackSegment *)scene_object(object)->model;
                    view_x = camera_x[viewport] - (camera_forward_x[viewport] * view_origin_back_x);
                    view_z = camera_z[viewport] - (camera_forward_z[viewport] * view_origin_back_z);
                    draw_segment(&track_segments[camera_segment]);
                    use_next_matrix(G_MTX_PUSH);
                    GFX(G_DISPLAY_LIST, track_segments[camera_segment].road);
                    lambo_scene_road((u32)&track_segments[camera_segment]);
                    GFX(G_DISPLAY_LIST, track_segments[camera_segment].walls);
                    if ((track_segments[camera_segment].scenery != 0) && lambo_scene_scenery(player_count < 2)) {
                        GFX(G_DISPLAY_LIST, track_segments[camera_segment].scenery);
                    }
                    GFX(G_POP_MATRIX, 0);
                    D_800986D8 = 0;
                    do {
                        candidate_segment = (s16)lambo_scene_row_entry(
                            *(s16 *)((u32)visibility_rows + (u32)(camera_segment * 0x14) + (u32)(D_800986D8 * 2)),
                            D_800986D8);
                        if (candidate_segment >= 0) {
                            D_8009870A = 0;
                            left = 0;
                            right = 0;
                            /* Coarse test: the mean of the sixteen points. */
                            scratch_x = (f32)track_points[track_segments[candidate_segment].points[0]].x;
                            scratch_z = (f32)track_points[track_segments[candidate_segment].points[0]].z;
                            D_800986F8 = 1;
                            do {
                                scratch_x += (f32)track_points[track_segments[candidate_segment].points[D_800986F8]].x;
                                scratch_z += (f32)track_points[track_segments[candidate_segment].points[D_800986F8]].z;
                                D_800986F8 += 1;
                            } while (D_800986F8 < 0x10);
                            scratch_x = (f32)((f64)scratch_x * 0.0625);
                            scratch_z = (f32)((f64)scratch_z * 0.0625);
                            segment = &track_segments[candidate_segment];
                            scratch_x = ((f32)(segment->origin_x + lambo_scene_row_residual((u32)segment, 0)) + scratch_x) - view_x;
                            segment = &track_segments[candidate_segment];
                            scratch_z = ((f32)(segment->origin_z + lambo_scene_row_residual((u32)segment, 1)) + scratch_z) - view_z;
                            scratch_distance = func_80075720((scratch_x * scratch_x) + (scratch_z * scratch_z));
                            scratch_facing = ((camera_forward_z[viewport] * scratch_z) + (scratch_x * camera_forward_x[viewport])) / scratch_distance;
                            if ((scratch_distance < visible_radius()) && (segment_cone < (f64)scratch_facing)) {
                                D_8009870A += 1;
                            } else {
                                /* Fine test: any point inside the cone, or
                                 * points on both sides of the view axis. */
                                point_index = 0;
                                for (;;) {
                                    D_800986E8 = track_segments[candidate_segment].points[point_index];
                                    segment = &track_segments[candidate_segment];
                                    scratch_x = ((f32)(segment->origin_x + lambo_scene_row_residual((u32)segment, 0)) + (f32)track_points[D_800986E8].x) - view_x;
                                    segment = &track_segments[candidate_segment];
                                    scratch_z = ((f32)(segment->origin_z + lambo_scene_row_residual((u32)segment, 1)) + (f32)track_points[D_800986E8].z) - view_z;
                                    scratch_distance = func_80075720((scratch_x * scratch_x) + (scratch_z * scratch_z));
                                    scratch_facing = ((camera_forward_z[viewport] * scratch_z) + (scratch_x * camera_forward_x[viewport])) / scratch_distance;
                                    if ((scratch_distance < visible_radius()) && (point_cone < (f64)scratch_facing)) {
                                        D_8009870A += 1;
                                        break;
                                    }
                                    if (0.0f < scratch_facing) {
                                        if (0.0f <= ((scratch_x * camera_forward_z[viewport]) - (camera_forward_x[viewport] * scratch_z))) {
                                            right += 1;
                                        } else {
                                            left += 1;
                                        }
                                    }
                                    point_index += 1;
                                    if (!(point_index < 0x10)) {
                                        break;
                                    }
                                }
                                if ((right != 0) && (left != 0)) {
                                    D_8009870A += 1;
                                }
                            }
                            if ((D_8009870A != 0) || lambo_scene_near_row()) {
                                draw_segment(&track_segments[candidate_segment]);
                                use_next_matrix(G_MTX_PUSH);
                                GFX(G_DISPLAY_LIST, track_segments[candidate_segment].road);
                                lambo_scene_road((u32)&track_segments[candidate_segment]);
                                GFX(G_DISPLAY_LIST, track_segments[candidate_segment].walls);
                                if ((track_segments[candidate_segment].scenery != 0) && lambo_scene_scenery(player_count < 2)) {
                                    GFX(G_DISPLAY_LIST, track_segments[candidate_segment].scenery);
                                }
                                GFX(G_POP_MATRIX, 0);
                                drawn_segments[lambo_scene_drawn_slot((u32)(s32)drawn_count)] = candidate_segment;
                                drawn_count += 1;
                            }
                        }
                        D_800986D8 += 1;
                    } while (lambo_scene_row_more(D_800986D8 < 0xa, D_800986D8));
                    drawn_segments[lambo_scene_drawn_slot((u32)(s32)drawn_count)] = -1;
                }

                /* Stage 8: the object's attached draw nodes. */
                if (hidden == 0) {
                    node_index = scene_object(object)->first_node;
                    while (node_index != -1) {
                        SceneNode *node = scene_node(node_index);
                        GFX(0xfa000000u,
                            (u32)node->colour[3] | ((u32)node->colour[0] << 24) | ((u32)node->colour[1] << 16) | ((u32)node->colour[2] << 8));
                        D_8009870A = (s16)scene_node(node_index)->flags;
                        if (D_8009870A & 8) {
                            node = scene_node(node_index);
                            func_80075278(scene_matrix(matrix_count), (f32)node->offset_x, (f32)node->offset_y, (f32)node->offset_z);
                            if (D_8009870A & 1) {
                                use_next_matrix(G_MTX_PUSH);
                            } else {
                                use_next_matrix(G_MTX_MULTIPLY);
                            }
                        }
                        if (D_8009870A & 8) {
                            func_80076024(scene_matrix(matrix_count), (f32)scene_node(node_index)->angle_14, 1.0f, 0.0f, 0.0f);
                            if (D_8009870A & 8) {
                                use_next_matrix(G_MTX_MULTIPLY);
                            } else if (D_8009870A & 1) {
                                use_next_matrix(G_MTX_PUSH);
                            } else {
                                use_next_matrix(G_MTX_MULTIPLY);
                            }
                        }
                        if (D_8009870A & 0x10) {
                            func_80076024(scene_matrix(matrix_count), (f32)scene_node(node_index)->angle_16, 0.0f, 1.0f, 0.0f);
                            if (D_8009870A & 8) {
                                use_next_matrix(G_MTX_MULTIPLY);
                            } else if (D_8009870A & 1) {
                                use_next_matrix(G_MTX_PUSH);
                            } else {
                                use_next_matrix(G_MTX_MULTIPLY);
                            }
                        }
                        if (D_8009870A & 0x20) {
                            func_80076024(scene_matrix(matrix_count), (f32)scene_node(node_index)->angle_18, 0.0f, 0.0f, 1.0f);
                            if (D_8009870A & 0x18) {
                                use_next_matrix(G_MTX_MULTIPLY);
                            } else if (D_8009870A & 1) {
                                use_next_matrix(G_MTX_PUSH);
                            } else {
                                use_next_matrix(G_MTX_MULTIPLY);
                            }
                        }
                        if (!(D_8009870A & 0x40)) {
                            if (D_8009870A & 4) {
                                detail_model = (DetailModel *)scene_node(node_index)->model;
                                if (detail_level != -1) {
                                    if ((race_mode == 4) && (viewport_bodies[1] == scene_node(node_index)->owner)) {
                                        GFX(G_DISPLAY_LIST, detail_model->lists[0]);
                                    } else {
                                        GFX(G_DISPLAY_LIST, detail_model->lists[detail_level]);
                                    }
                                } else if (object_distance < (s32)detail_model->thresholds[7]) {
                                    D_800986D8 = 0;
                                    do {
                                        if (object_distance < (s32)detail_model->thresholds[D_800986D8]) {
                                            break;
                                        }
                                        D_800986D8 += 1;
                                    } while (D_800986D8 < 8);
                                    D_800986D8 += detail_bias;
                                    if (D_800986D8 >= 8) {
                                        D_800986D8 = 7;
                                    }
                                    GFX(G_DISPLAY_LIST, detail_model->lists[D_800986D8]);
                                }
                                if (object_flags & 4) {
                                    lambo_scene_spray((u16)D_800986E8);
                                }
                            } else {
                                GFX(G_DISPLAY_LIST, scene_node(node_index)->model);
                            }
                        }
                        if (D_8009870A & 2) {
                            GFX(G_POP_MATRIX, 0);
                        }
                        node_index = scene_node(node_index)->next;
                    }
                }
            } else {
                scene_object(object)->matrix = (s16)0xffff;
            }
            lambo_scene_object_end();
            object = scene_object(object)->next;
        } while (object != -1);
    }
    lambo_scene_end();
}
