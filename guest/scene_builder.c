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
    vehicles[object].matrix = (s16)0xffff;
    *hidden = 1;
}

/* Split a 16.16 sine/cosine pair into the halves a fixed-point matrix
 * stores separately. */
ALWAYS_INLINE void split_rotation(f32 turn_sine, f32 turn_cosine) {
    fixed_value = (s32)(turn_sine * 65536.0f);
    fixed_sin_high = (s16)(fixed_value >> 16);
    fixed_sin_low = (u16)fixed_value;
    fixed_value = -fixed_value;
    fixed_negative_high = (s16)(fixed_value >> 16);
    fixed_negative_low = (u16)fixed_value;
    fixed_value = (s32)(turn_cosine * 65536.0f);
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
    GFX(command, rsp_address(scene_matrix(matrix_index)));
    matrix_index += 1;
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
        GFX(SET_PICTURE | PIXELS_COLOR_16, small); \
        GFX(TILE_SYNC, 0); \
        GFX(SET_TILE | TILE_PALETTES, 0x07000000u); \
        GFX(LOAD_SYNC, 0); \
        GFX(LOAD_PALETTE, 0x0703c000u); \
        GFX(PIPE_SYNC, 0); \
        GFX(SET_PICTURE | PIXELS_PALETTE_16, large); \
        GFX(SET_TILE | PIXELS_PALETTE_16, 0x07018060u); \
        GFX(LOAD_SYNC, 0); \
        GFX(LOAD_BLOCK, 0x073ff200u); \
        GFX(PIPE_SYNC, 0); \
        GFX(SET_TILE | PIXELS_PALETTE_4 | TILE_LINE(4), 0x00018060u); \
        GFX(SET_TILE_SIZE, 0x000fc0fcu); \
    } while (0)

ALWAYS_INLINE void draw_segment(TrackSegment *segment) {
    make_move_matrix(scene_matrix(matrix_index), (f32)segment->origin_x, 0.0f, (f32)segment->origin_z);
}

ALWAYS_INLINE f32 visible_radius(void) {
    return *(f32 *)((u32)visibility_radius + (u32)((race_circuit * 0x14) + (player_count * 4)));
}

__attribute__((section(".recomp_patch")))
void draw_scene(s16 object) {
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
            object_flags = (s16)vehicles[object].flags;
            if (object_flags & OBJECT_ATTACHED) {
                root = vehicles[object].parent_object;
            } else {
                root = object;
            }
            detail_bias = detail_bias_by_players[player_count];
            if ((race_phase != PHASE_MENUS) && (vehicle_of_channel[viewport] != root)) {
                detail_bias += 1;
            }

            /* Stage 1: reject objects behind or far from this viewport. */
            if (!(object_flags & (OBJECT_ATTACHED | OBJECT_ALWAYS_DRAWN))) {
                if ((vehicle_of_channel[viewport] == object) && ((s32)camera_distance[viewport] < 0x65)) {
                    hide(object, &hidden);
                } else {
                    view_x = camera_x[viewport] - (camera_forward_x[viewport] * 1000.0f);
                    view_z = camera_z[viewport] - (camera_forward_z[viewport] * 1000.0f);
                    delta_x = vehicles[object].position_x - view_x;
                    delta_z = vehicles[object].position_z - view_z;
                    scratch_object_distance = square_root((delta_x * delta_x) + (delta_z * delta_z));
                    scratch_facing = ((camera_forward_z[viewport] * delta_z) + (delta_x * camera_forward_x[viewport])) / scratch_object_distance;
                    if ((object_cull_distance < scratch_object_distance) || ((f64)scratch_facing < object_cull_facing)) {
                        hide(object, &hidden);
                    } else {
                        hidden = 0;
                    }
                }
            } else if (object_flags & OBJECT_ATTACHED) {
                row = vehicles[vehicles[object].parent_object].matrix;
                if (row < 0) {
                    hide(object, &hidden);
                } else {
                    hidden = 0;
                }
            } else {
                hidden = 0;
            }

            if ((object_flags & (OBJECT_FIXED | OBJECT_MOVING)) && (hidden == 0)) {
                /* Stage 2: lights. A change of light set or scale costs a new
                 * slot; children reuse the slot their root recorded. */
                if ((vehicles[root].light != cached_light) || (vehicles[root].light_scale != cached_light_scale)) {
                    cached_light = vehicles[root].light;
                    cached_light_scale = vehicles[root].light_scale;
                    if (root == object) {
                        lights = (const SceneLights *)track_header->environments[cached_light].lights;
                        load_lights(lights);
                        if (player_count < 3) {
                            GFX(RUN_LIST, light_lists_shared[light_count]);
                        } else {
                            GFX(RUN_LIST, light_lists_split[light_count]);
                        }
                        vehicles[object].light_slot = light_count;
                        light_count += 1;
                    } else if (player_count < 3) {
                        GFX(RUN_LIST, light_lists_shared[vehicles[root].light_slot]);
                    } else {
                        GFX(RUN_LIST, light_lists_split[vehicles[root].light_slot]);
                    }
                }

                /* Stage 3: model matrices. Flag 4 reuses the parent's four
                 * matrices; otherwise build translation and three rotations. */
                if (object_flags & OBJECT_AT_PARENT) {
                    vehicles[object].matrix = row;
                    GFX(PUSH_LOAD_MATRIX, rsp_address(scene_matrix(row)));
                    row += 1;
                    GFX(MULTIPLY_MATRIX, rsp_address(WORLD_SCALE_MATRIX));
                    GFX(MULTIPLY_MATRIX, rsp_address(scene_matrix(row)));
                    row += 1;
                    GFX(MULTIPLY_MATRIX, rsp_address(scene_matrix(row)));
                    row += 1;
                    GFX(MULTIPLY_MATRIX, rsp_address(scene_matrix(row)));
                    row += 1;
                } else {
                    vehicles[object].matrix = matrix_index;
                    row = vehicles[object].parent_object;
                    if (row != -1) {
                        Vehicle *parent = &vehicles[row];
                        make_move_matrix(scene_matrix(matrix_index),
                            (f32)((f64)parent->position_x * parent_scale[0]),
                            (f32)((f64)parent->position_y * parent_scale[1]),
                            (f32)((f64)parent->position_z * parent_scale[2]));
                    } else {
                        Vehicle *self = &vehicles[object];
                        make_move_matrix(scene_matrix(matrix_index),
                            (f32)((f64)self->position_x * object_scale[0]),
                            (f32)((f64)self->position_y * object_scale[1]),
                            (f32)((f64)self->position_z * object_scale[2]));
                    }
                    use_next_matrix(PUSH_LOAD_MATRIX);
                    GFX(MULTIPLY_MATRIX, rsp_address(WORLD_SCALE_MATRIX));
                    if (vehicles[object].turns & PAIR_ROLL) {
                        split_rotation(vehicles[object].roll_sin, vehicles[object].roll_cos);
                        rotation_about_z(scene_matrix(matrix_index));
                    } else {
                        make_turn_matrix(scene_matrix(matrix_index), (f32)(vehicles[object].rotation_z >> 6), 0.0f, 0.0f, 1.0f);
                    }
                    use_next_matrix(MULTIPLY_MATRIX);
                    if (vehicles[object].turns & PAIR_PITCH) {
                        split_rotation(vehicles[object].pitch_sin, vehicles[object].pitch_cos);
                        rotation_about_x(scene_matrix(matrix_index));
                    } else {
                        make_turn_matrix(scene_matrix(matrix_index), (f32)(vehicles[object].rotation_x >> 6), 1.0f, 0.0f, 0.0f);
                    }
                    use_next_matrix(MULTIPLY_MATRIX);
                    if (vehicles[object].turns & PAIR_FACING) {
                        split_rotation(vehicles[object].facing_x, vehicles[object].facing_z);
                        rotation_about_y(scene_matrix(matrix_index));
                    } else {
                        make_turn_matrix(scene_matrix(matrix_index), (f32)(vehicles[object].rotation_y >> 6), 0.0f, 1.0f, 0.0f);
                    }
                    use_next_matrix(MULTIPLY_MATRIX);
                }

                if (object_flags & OBJECT_MATRICES) {
                    if (((race_phase == PHASE_MENUS) || (player_count < 3) || (vehicles[object].parent_object == viewport_vehicle)) && (hidden == 0)) {
                        GFX(CLEAR_GEOMETRY, 0x00020200u);
                        GFX(0x04003cefu, (u32)(vehicles[object].matrix_block << 9) + (u32)(task_index << 8) + car_vertices);
                    } else {
                        vehicles[object].matrix = (s16)0xffff;
                        hidden += 1;
                    }
                }

                /* Stage 4: scaled distance from the viewport, which selects
                 * every distance-dependent model below. */
                if (object_flags & OBJECT_ATTACHED) {
                    row = vehicles[object].parent_object;
                } else {
                    row = object;
                }
                delta_x = (f32)((f64)(vehicles[row].position_x - camera_x[viewport]) * distance_scale[0]);
                delta_y = (f32)((f64)(vehicles[row].position_y - camera_y[viewport]) * distance_scale[1]);
                delta_z = (f32)((f64)(vehicles[row].position_z - camera_z[viewport]) * distance_scale[2]);
                object_distance = (s16)(s32)square_root((delta_x * delta_x) + (delta_y * delta_y) + (delta_z * delta_z));
                if (player_count >= 3) {
                    object_distance = (s16)(s32)((f64)object_distance * 1.5);
                }
                object_distance = (s16)lambo_scene_object_distance(object_distance);

                /* Stage 5: the object's own model. */
                if ((object_flags & CAR_IN_RACE) && (hidden == 0)) {
                    detail_model = (DetailModel *)vehicles[object].model;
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
                        GFX(RUN_LIST, detail_model->lists[detail_level]);
                    } else {
                        vehicles[object].matrix = (s16)0xffff;
                        hidden += 1;
                        detail_level = -1;
                    }
                } else {
                    detail_level = -1;
                    if (((object_distance < 0x96) || (object_flags & OBJECT_ALWAYS_DRAWN)) && !(object_flags & OBJECT_TRACK) && (hidden == 0)) {
                        if (!(object_flags & OBJECT_BANNER)) {
                            GFX(RUN_LIST, vehicles[object].model);
                        } else {
                            if (vehicles[object].speed != 0) {
                                second_index = 2;
                            } else if (race_mode != MODE_ARCADE) {
                                if (index_b >= lap_count) {
                                    second_index = 1;
                                } else {
                                    second_index = 0;
                                }
                            } else if (index_b < 2) {
                                second_index = 0;
                            } else if (index_b < lap_count) {
                                second_index = 2;
                            } else {
                                second_index = 1;
                            }
                            if (second_index == 0) {
                                draw_waving_cloth(START_BANNER, START_BANNER_PALETTE, 9, 4, 0x100, 0x40, 0x80, 0x30, 0x10, 0x10, 1);
                            } else if (second_index == 1) {
                                draw_waving_cloth(FINISH_BANNER, FINISH_BANNER_PALETTE, 9, 4, 0x100, 0x40, 0x80, 0x30, 0x10, 0x10, 1);
                            } else if (second_index == 2) {
                                draw_waving_cloth(CHECK_BANNER, CHECK_BANNER_PALETTE, 9, 4, 0x100, 0x40, 0x80, 0x30, 0x10, 0x10, 1);
                            }
                        }
                    } else {
                        vehicles[object].matrix = (s16)0xffff;
                        hidden += 1;
                    }
                }

                /* Stage 6: textures and tile window for flagged objects. */
                if (object_flags & OBJECT_REFLECTION) {
                    unsigned_index = (u16)vehicles[vehicles[object].parent_object].channel;
                    if (!((s32)unsigned_index < 5)) {
                        unsigned_index = (u16)(unsigned_index - 4);
                    }
                    if (race_phase < PHASE_INTRO) {
                        LOAD_TEXTURES(CLOUD_PALETTE, CLOUD_PICTURE);
                    } else {
                        LOAD_TEXTURES(track_header->reflection_palettes[racers[unsigned_index].in_tunnel],
                            track_header->reflection_images[racers[unsigned_index].in_tunnel]);
                    }
                }
                if (object_flags & (OBJECT_REFLECTION | OBJECT_TEXTURE_WINDOW)) {
                    tile_left = vehicles[object].texture_u;
                    tile_top = vehicles[object].texture_v;
                    tile_right = (s16)(vehicles[object].texture_width + tile_left);
                    tile_bottom = (s16)(vehicles[object].texture_height + tile_top);
                    GFX((u32)((tile_left & 0xfff) << 12) | SET_TILE_SIZE | (u32)(tile_top & 0xfff),
                        (u32)((tile_right & 0xfff) << 12) | (u32)(tile_bottom & 0xfff));
                }

                /* Stage 7: the track root draws the camera's segment, then
                 * each segment in that segment's visibility row that passes
                 * the radius and view-cone tests. */
                if (object_flags & OBJECT_TRACK) {
                    TrackSegment *segment;
                    /* One answer for the whole walk. */
                    const f32 radius = lambo_scene_radius(visible_radius(), race_circuit, player_count);
                    const f64 segment_limit = lambo_scene_cone(segment_cone);
                    const f64 point_limit = lambo_scene_cone(point_cone);
                    camera_segment = camera_segments[viewport];
                    drawn_segments[drawn_count] = camera_segment;
                    drawn_count += 1;
                    track_segments = (TrackSegment *)vehicles[object].model;
                    view_x = camera_x[viewport] - (camera_forward_x[viewport] * view_origin_back_x);
                    view_z = camera_z[viewport] - (camera_forward_z[viewport] * view_origin_back_z);
                    draw_segment(&track_segments[camera_segment]);
                    use_next_matrix(PUSH_MATRIX);
                    GFX(RUN_LIST, track_segments[camera_segment].road);
                    lambo_scene_road((u32)&track_segments[camera_segment]);
                    GFX(RUN_LIST, track_segments[camera_segment].walls);
                    if ((track_segments[camera_segment].scenery != 0) && lambo_scene_scenery(player_count < 2)) {
                        GFX(RUN_LIST, track_segments[camera_segment].scenery);
                    }
                    GFX(POP_MATRIX, 0);
                    counter = 0;
                    do {
                        candidate_segment = (s16)lambo_scene_row_entry(
                            visibility_rows[camera_segment].segment[counter],
                            counter);
                        if (candidate_segment >= 0) {
                            fourth_index = 0;
                            left = 0;
                            right = 0;
                            /* Coarse test: the mean of the sixteen points. */
                            scratch_x = (f32)track_vertices[track_segments[candidate_segment].points[0]].x;
                            scratch_z = (f32)track_vertices[track_segments[candidate_segment].points[0]].z;
                            second_index = 1;
                            do {
                                scratch_x += (f32)track_vertices[track_segments[candidate_segment].points[second_index]].x;
                                scratch_z += (f32)track_vertices[track_segments[candidate_segment].points[second_index]].z;
                                second_index += 1;
                            } while (second_index < 0x10);
                            scratch_x = (f32)((f64)scratch_x * 0.0625);
                            scratch_z = (f32)((f64)scratch_z * 0.0625);
                            segment = &track_segments[candidate_segment];
                            scratch_x = ((f32)(segment->origin_x + lambo_scene_row_residual((u32)segment, 0)) + scratch_x) - view_x;
                            segment = &track_segments[candidate_segment];
                            scratch_z = ((f32)(segment->origin_z + lambo_scene_row_residual((u32)segment, 1)) + scratch_z) - view_z;
                            scratch_distance = square_root((scratch_x * scratch_x) + (scratch_z * scratch_z));
                            scratch_facing = ((camera_forward_z[viewport] * scratch_z) + (scratch_x * camera_forward_x[viewport])) / scratch_distance;
                            if ((scratch_distance < radius) && (segment_limit < (f64)scratch_facing)) {
                                fourth_index += 1;
                            } else {
                                /* Fine test: any point inside the cone, or
                                 * points on both sides of the view axis. */
                                point_index = 0;
                                for (;;) {
                                    row = track_segments[candidate_segment].points[point_index];
                                    segment = &track_segments[candidate_segment];
                                    scratch_x = ((f32)(segment->origin_x + lambo_scene_row_residual((u32)segment, 0)) + (f32)track_vertices[row].x) - view_x;
                                    segment = &track_segments[candidate_segment];
                                    scratch_z = ((f32)(segment->origin_z + lambo_scene_row_residual((u32)segment, 1)) + (f32)track_vertices[row].z) - view_z;
                                    scratch_distance = square_root((scratch_x * scratch_x) + (scratch_z * scratch_z));
                                    scratch_facing = ((camera_forward_z[viewport] * scratch_z) + (scratch_x * camera_forward_x[viewport])) / scratch_distance;
                                    if ((scratch_distance < radius) && (point_limit < (f64)scratch_facing)) {
                                        fourth_index += 1;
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
                                    fourth_index += 1;
                                }
                            }
                            if ((fourth_index != 0) || lambo_scene_near_row()) {
                                draw_segment(&track_segments[candidate_segment]);
                                use_next_matrix(PUSH_MATRIX);
                                GFX(RUN_LIST, track_segments[candidate_segment].road);
                                lambo_scene_road((u32)&track_segments[candidate_segment]);
                                GFX(RUN_LIST, track_segments[candidate_segment].walls);
                                if ((track_segments[candidate_segment].scenery != 0) && lambo_scene_scenery(player_count < 2)) {
                                    GFX(RUN_LIST, track_segments[candidate_segment].scenery);
                                }
                                GFX(POP_MATRIX, 0);
                                drawn_segments[lambo_scene_drawn_slot((u32)(s32)drawn_count)] = candidate_segment;
                                drawn_count += 1;
                            }
                        }
                        counter += 1;
                    } while (lambo_scene_row_more(counter < 0xa, counter));
                    drawn_segments[lambo_scene_drawn_slot((u32)(s32)drawn_count)] = -1;
                }

                /* Stage 8: the object's attached draw nodes. */
                if (hidden == 0) {
                    s32 nodes = 0;
                    const s32 lamp_from = object_flags & CAR_IN_RACE ? WHEELS : PART_SLOTS;
                    node_index = vehicles[object].first_part;
                    while (node_index != -1) {
                        Part *node = &parts[node_index];
                        /* A car's fifth part is its brake lamp, which comes and goes. */
                        if (nodes++ == lamp_from) lambo_scene_lamp_begin((u16)object);
                        GFX(SET_PRIMITIVE_COLOR,
                            (u32)node->color[3] | ((u32)node->color[0] << 24) | ((u32)node->color[1] << 16) | ((u32)node->color[2] << 8));
                        part_flags = (s16)parts[node_index].flags;
                        if (part_flags & PART_MOVE) {
                            node = &parts[node_index];
                            make_move_matrix(scene_matrix(matrix_index), (f32)node->offset_x, (f32)node->height, (f32)node->offset_z);
                            if (part_flags & PART_PUSH) {
                                use_next_matrix(PUSH_MATRIX);
                            } else {
                                use_next_matrix(MULTIPLY_MATRIX);
                            }
                        }
                        if (part_flags & PART_MOVE) {
                            make_turn_matrix(scene_matrix(matrix_index), (f32)parts[node_index].tilt_angle, 1.0f, 0.0f, 0.0f);
                            if (part_flags & PART_MOVE) {
                                use_next_matrix(MULTIPLY_MATRIX);
                            } else if (part_flags & PART_PUSH) {
                                use_next_matrix(PUSH_MATRIX);
                            } else {
                                use_next_matrix(MULTIPLY_MATRIX);
                            }
                        }
                        if (part_flags & PART_STEER) {
                            make_turn_matrix(scene_matrix(matrix_index), (f32)parts[node_index].steer_angle, 0.0f, 1.0f, 0.0f);
                            if (part_flags & PART_MOVE) {
                                use_next_matrix(MULTIPLY_MATRIX);
                            } else if (part_flags & PART_PUSH) {
                                use_next_matrix(PUSH_MATRIX);
                            } else {
                                use_next_matrix(MULTIPLY_MATRIX);
                            }
                        }
                        if (part_flags & PART_ROLL) {
                            make_turn_matrix(scene_matrix(matrix_index), (f32)parts[node_index].roll_angle, 0.0f, 0.0f, 1.0f);
                            if (part_flags & (PART_MOVE | PART_STEER)) {
                                use_next_matrix(MULTIPLY_MATRIX);
                            } else if (part_flags & PART_PUSH) {
                                use_next_matrix(PUSH_MATRIX);
                            } else {
                                use_next_matrix(MULTIPLY_MATRIX);
                            }
                        }
                        if (!(part_flags & PART_HIDDEN)) {
                            if (part_flags & PART_DETAIL) {
                                detail_model = (DetailModel *)parts[node_index].mesh;
                                if (detail_level != -1) {
                                    if ((race_mode == MODE_DEMO) && (vehicle_of_channel[1] == parts[node_index].object)) {
                                        GFX(RUN_LIST, detail_model->lists[0]);
                                    } else {
                                        GFX(RUN_LIST, detail_model->lists[detail_level]);
                                    }
                                } else if (object_distance < (s32)detail_model->thresholds[7]) {
                                    counter = 0;
                                    do {
                                        if (object_distance < (s32)detail_model->thresholds[counter]) {
                                            break;
                                        }
                                        counter += 1;
                                    } while (counter < 8);
                                    counter += detail_bias;
                                    if (counter >= 8) {
                                        counter = 7;
                                    }
                                    GFX(RUN_LIST, detail_model->lists[counter]);
                                }
                                if (object_flags & OBJECT_AT_PARENT) {
                                    lambo_scene_spray((u16)row);
                                }
                            } else {
                                GFX(RUN_LIST, parts[node_index].mesh);
                            }
                        }
                        if (part_flags & PART_POP) {
                            GFX(POP_MATRIX, 0);
                        }
                        node_index = parts[node_index].next_part;
                    }
                    if (nodes > lamp_from) lambo_scene_object_end();
                }
            } else {
                vehicles[object].matrix = (s16)0xffff;
            }
            lambo_scene_object_end();
            object = vehicles[object].previous_object;
        } while (object != -1);
    }
    lambo_scene_end();
}
