#include "scene_builder.h"
#include "camera_mount.h"
#include "mirror_view.h"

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

/* A fixed-point matrix holds the whole parts of its sixteen entries first, two
 * to a word, then the fractions. This word is an entry of one and an entry of
 * zero. */
#define FIXED_ONE_HIGH 0x10000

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
    matrix->w[5] = FIXED_ONE_HIGH;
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
    matrix->w[0] = FIXED_ONE_HIGH;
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
    const s32 full = (f64)cached_light_scale == 1.0;
    SceneLights *slot = scene_light(light_count);
    for (s32 i = 0; i < 3; ++i) {
        const u8 first = full ? source->first[i] : light_byte((f32)source->first[i] * cached_light_scale);
        const u8 second = full ? source->second[i] : light_byte((f32)source->second[i] * cached_light_scale);
        slot->first[i] = slot->first_copy[i] = first;
        slot->second[i] = slot->second_copy[i] = second;
        slot->ambient[i] = slot->ambient_copy[i] = source->ambient[i];
        slot->first_direction[i] = source->first_direction[i];
        slot->second_direction[i] = source->second_direction[i];
    }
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

/* An object that is not drawn has no matrix. Objects attached to it, and the
 * code that reads its matrix later, test for that. */
#define NO_MATRIX (-1)
#define NO_DETAIL (-1)
ALWAYS_INLINE void hide(s16 object, s16 *hidden) {
    vehicles[object].matrix = NO_MATRIX;
    *hidden = 1;
}

/* The view starts this far behind the camera when objects are tested. */
#define VIEW_BACK 1000.0f
/* The player's own car is not drawn when the camera is this close to it. From the
 * hood the player sees the front of it. */
#define INSIDE_CAR 101
/* Scaled distance up to which an object with a single model is drawn. */
#define MODEL_DISTANCE 150

/* Step 1: an object behind or far from this viewport is hidden, and so is an
 * object attached to a hidden one. Leaves the parent's matrix in row. */
ALWAYS_INLINE void find_hidden(s16 object, s16 *hidden) {
    *hidden = 0;
    if (object_flags & OBJECT_ATTACHED) {
        row = vehicles[vehicles[object].parent_object].matrix;
        if (row < 0) hide(object, hidden);
        return;
    }
    if ((object_flags & OBJECT_ALWAYS_DRAWN) && (!is_mirror_view() || (object_flags & OBJECT_TRACK))) return;
    if ((vehicle_of_channel[viewport] == object) && ((s32)camera_distance[viewport] < INSIDE_CAR) &&
        (camera_mount_of(viewport) != CAMERA_MOUNT_HOOD)) {
        hide(object, hidden);
        return;
    }
    const f32 view_x = camera_x[viewport] - (camera_forward_x[viewport] * VIEW_BACK);
    const f32 view_z = camera_z[viewport] - (camera_forward_z[viewport] * VIEW_BACK);
    delta_x = vehicles[object].position_x - view_x;
    delta_z = vehicles[object].position_z - view_z;
    scratch_object_distance = square_root((delta_x * delta_x) + (delta_z * delta_z));
    scratch_facing = ((camera_forward_z[viewport] * delta_z) + (delta_x * camera_forward_x[viewport])) / scratch_object_distance;
    if ((object_cull_distance < scratch_object_distance) || ((f64)scratch_facing < object_cull_facing)) {
        hide(object, hidden);
    }
}

/* Step 2: a change of light set or brightness costs a new slot. Attached
 * objects use the slot that the object they belong to recorded. */
ALWAYS_INLINE void select_lights(s16 object, s16 root) {
    if ((vehicles[root].light == cached_light) && (vehicles[root].light_scale == cached_light_scale)) return;
    cached_light = vehicles[root].light;
    cached_light_scale = vehicles[root].light_scale;
    if (root == object) {
        load_lights((const SceneLights *)track_header->environments[cached_light].lights);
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

/* Step 3, for an object that stands exactly where its parent does: the
 * parent's four matrices, from row on. */
ALWAYS_INLINE void use_parent_matrices(s16 object) {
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
}

/* Step 3, for any other object: its place and three rotations. A rotation is
 * a sine and cosine pair or an angle in 64ths of a degree. */
#define WHOLE_DEGREES(angle) ((f32)((angle) >> 6))
ALWAYS_INLINE void make_object_matrices(s16 object) {
    vehicles[object].matrix = matrix_index;
    row = vehicles[object].parent_object;
    if (row != NO_OBJECT) {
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
        make_turn_matrix(scene_matrix(matrix_index), WHOLE_DEGREES(vehicles[object].rotation_z), 0.0f, 0.0f, 1.0f);
    }
    use_next_matrix(MULTIPLY_MATRIX);
    if (vehicles[object].turns & PAIR_PITCH) {
        split_rotation(vehicles[object].pitch_sin, vehicles[object].pitch_cos);
        rotation_about_x(scene_matrix(matrix_index));
    } else {
        make_turn_matrix(scene_matrix(matrix_index), WHOLE_DEGREES(vehicles[object].rotation_x), 1.0f, 0.0f, 0.0f);
    }
    use_next_matrix(MULTIPLY_MATRIX);
    if (vehicles[object].turns & PAIR_FACING) {
        split_rotation(vehicles[object].facing_x, vehicles[object].facing_z);
        rotation_about_y(scene_matrix(matrix_index));
    } else {
        make_turn_matrix(scene_matrix(matrix_index), WHOLE_DEGREES(vehicles[object].rotation_y), 0.0f, 1.0f, 0.0f);
    }
    use_next_matrix(MULTIPLY_MATRIX);
}

/* The vertices of a car's shadow, one set for each of the two frames. With
 * three or four players only the player's own car has them. */
#define LOAD_SIXTEEN_SHADOW_VERTICES 0x04003cefu
#define LIGHTING_AND_SMOOTH 0x00020200u
ALWAYS_INLINE void load_shadow_vertices(s16 object, s16 *hidden) {
    if (((race_phase == PHASE_MENUS) || (player_count < 3) || (vehicles[object].parent_object == viewport_vehicle)) && (*hidden == 0)) {
        GFX(CLEAR_GEOMETRY, LIGHTING_AND_SMOOTH);
        GFX(LOAD_SIXTEEN_SHADOW_VERTICES, (u32)matrix_row(vehicles[object].matrix_block, task_index * MATRIX_ROWS));
    } else {
        hide(object, hidden);
    }
}

/* Step 4: the scaled distance from the camera. It selects every model that
 * comes in several degrees of detail. */
ALWAYS_INLINE void measure_distance(s16 object) {
    row = object_flags & OBJECT_ATTACHED ? vehicles[object].parent_object : object;
    delta_x = (f32)((f64)(vehicles[row].position_x - camera_x[viewport]) * distance_scale[0]);
    delta_y = (f32)((f64)(vehicles[row].position_y - camera_y[viewport]) * distance_scale[1]);
    delta_z = (f32)((f64)(vehicles[row].position_z - camera_z[viewport]) * distance_scale[2]);
    object_distance = (s16)(s32)square_root((delta_x * delta_x) + (delta_y * delta_y) + (delta_z * delta_z));
    if (player_count >= 3) {
        object_distance = (s16)(s32)((f64)object_distance * 1.5);
    }
    object_distance = (s16)lambo_scene_object_distance(object_distance);
}

/* The list of detail_model for this distance goes into *level. The model is
 * out of sight past its last threshold. */
ALWAYS_INLINE s32 detail_model_in_sight(void) {
    return object_distance < (s32)detail_model->thresholds[DETAIL_LEVELS - 1];
}
ALWAYS_INLINE void find_detail(s16 *level) {
    *level = 0;
    do {
        if (object_distance < (s32)detail_model->thresholds[*level]) break;
        *level += 1;
    } while (*level < DETAIL_LEVELS);
    *level += detail_bias;
    if (*level >= DETAIL_LEVELS) *level = DETAIL_LEVELS - 1;
}

/* The banner over the line. An arcade checkpoint has its own. */
enum { BANNER_START = 0, BANNER_FINISH = 1, BANNER_CHECK = 2 };
#define draw_banner_cloth(picture, palette) \
    draw_waving_cloth(picture, palette, 9, 4, 256, 64, 128, 48, 16, 16, 1)
ALWAYS_INLINE void draw_banner(s16 object) {
    if (vehicles[object].speed != 0) {
        banner = BANNER_CHECK;
    } else if (race_mode != MODE_ARCADE) {
        banner = leader_lap >= lap_count ? BANNER_FINISH : BANNER_START;
    } else if (leader_lap < 2) {
        banner = BANNER_START;
    } else if (leader_lap < lap_count) {
        banner = BANNER_CHECK;
    } else {
        banner = BANNER_FINISH;
    }
    if (banner == BANNER_START) {
        draw_banner_cloth(START_BANNER, START_BANNER_PALETTE);
    } else if (banner == BANNER_FINISH) {
        draw_banner_cloth(FINISH_BANNER, FINISH_BANNER_PALETTE);
    } else if (banner == BANNER_CHECK) {
        draw_banner_cloth(CHECK_BANNER, CHECK_BANNER_PALETTE);
    }
}

/* Step 5: the object's own model. Leaves the degree of detail for its parts. */
ALWAYS_INLINE void draw_own_model(s16 object, s16 *hidden) {
    detail_level = NO_DETAIL;
    if ((object_flags & CAR_IN_RACE) && (*hidden == 0)) {
        detail_model = (DetailModel *)vehicles[object].model;
        if (detail_model_in_sight()) {
            find_detail(&detail_level);
            GFX(RUN_LIST, detail_model->lists[detail_level]);
        } else {
            hide(object, hidden);
        }
    } else if (((object_distance < MODEL_DISTANCE) || (object_flags & OBJECT_ALWAYS_DRAWN)) && !(object_flags & OBJECT_TRACK) && (*hidden == 0)) {
        if (object_flags & OBJECT_BANNER) {
            draw_banner(object);
        } else {
            GFX(RUN_LIST, vehicles[object].model);
        }
    } else {
        hide(object, hidden);
    }
}

/* Step 6: the picture a car's paint reflects, and the part of a picture that
 * an object shows. */
ALWAYS_INLINE void load_reflection(s16 object) {
    reflection_channel = (u16)vehicles[vehicles[object].parent_object].channel;
    if (reflection_channel >= FIRST_COMPUTER_CHANNEL) {
        reflection_channel = (u16)(reflection_channel - (FIRST_COMPUTER_CHANNEL - 1));
    }
    if (race_phase < PHASE_INTRO) {
        LOAD_TEXTURES(CLOUD_PALETTE, CLOUD_PICTURE);
    } else {
        LOAD_TEXTURES(track_header->reflection_palettes[racers[reflection_channel].in_tunnel],
            track_header->reflection_images[racers[reflection_channel].in_tunnel]);
    }
}

ALWAYS_INLINE void set_texture_window(s16 object) {
    tile_left = vehicles[object].texture_u;
    tile_top = vehicles[object].texture_v;
    tile_right = (s16)(vehicles[object].texture_width + tile_left);
    tile_bottom = (s16)(vehicles[object].texture_height + tile_top);
    GFX((u32)((tile_left & 0xfff) << 12) | SET_TILE_SIZE | (u32)(tile_top & 0xfff),
        (u32)((tile_right & 0xfff) << 12) | (u32)(tile_bottom & 0xfff));
}

/* Where the walk over the track looks from, and the limits of its tests. The
 * host answers once for the whole walk. */
typedef struct {
    f32 x, z;
    f32 radius;
    f64 segment_limit, point_limit;     /* cosine of the angle to the view axis */
} TrackView;

ALWAYS_INLINE void draw_track_segment(s16 segment) {
    make_move_matrix(scene_matrix(matrix_index), (f32)track_segments[segment].origin_x, 0.0f,
                     (f32)track_segments[segment].origin_z);
    use_next_matrix(PUSH_MATRIX);
    GFX(RUN_LIST, track_segments[segment].road);
    lambo_scene_road((u32)&track_segments[segment]);
    GFX(RUN_LIST, track_segments[segment].walls);
    if ((track_segments[segment].scenery != 0) && lambo_scene_scenery(player_count < 2)) {
        GFX(RUN_LIST, track_segments[segment].scenery);
    }
    GFX(POP_MATRIX, 0);
}

/* Distance and direction of a point of candidate_segment from the view. */
ALWAYS_INLINE void aim_at_point(const TrackView *view, f32 x, f32 z) {
    TrackSegment *segment = &track_segments[candidate_segment];
    scratch_x = ((f32)(segment->origin_x + lambo_scene_row_residual((u32)segment, 0)) + x) - view->x;
    segment = &track_segments[candidate_segment];
    scratch_z = ((f32)(segment->origin_z + lambo_scene_row_residual((u32)segment, 1)) + z) - view->z;
    scratch_distance = square_root((scratch_x * scratch_x) + (scratch_z * scratch_z));
    scratch_facing = ((camera_forward_z[viewport] * scratch_z) + (scratch_x * camera_forward_x[viewport])) / scratch_distance;
}

/* Tests the mean of the segment's points first, then each point. The segment
 * is in view when a point is, or when it has points on both sides of the view
 * axis. Counts into in_view. */
ALWAYS_INLINE void test_segment(const TrackView *view) {
    s16 left = 0, right = 0;
    in_view = 0;
    scratch_x = (f32)track_vertices[track_segments[candidate_segment].points[0]].x;
    scratch_z = (f32)track_vertices[track_segments[candidate_segment].points[0]].z;
    second_index = 1;
    do {
        scratch_x += (f32)track_vertices[track_segments[candidate_segment].points[second_index]].x;
        scratch_z += (f32)track_vertices[track_segments[candidate_segment].points[second_index]].z;
        second_index += 1;
    } while (second_index < SEGMENT_POINTS);
    scratch_x = (f32)((f64)scratch_x * (1.0 / SEGMENT_POINTS));
    scratch_z = (f32)((f64)scratch_z * (1.0 / SEGMENT_POINTS));
    aim_at_point(view, scratch_x, scratch_z);
    if ((scratch_distance < view->radius) && (view->segment_limit < (f64)scratch_facing)) {
        in_view += 1;
        return;
    }
    point_index = 0;
    do {
        row = track_segments[candidate_segment].points[point_index];
        aim_at_point(view, (f32)track_vertices[row].x, (f32)track_vertices[row].z);
        if ((scratch_distance < view->radius) && (view->point_limit < (f64)scratch_facing)) {
            in_view += 1;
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
    } while (point_index < SEGMENT_POINTS);
    if ((right != 0) && (left != 0)) in_view += 1;
}

/* Step 7: the track draws the camera's segment, then each segment of that
 * segment's visibility row that is in view. drawn_segments lists them all. */
ALWAYS_INLINE void draw_track(s16 object) {
    TrackView view;
    /* The mirror is small, so it reaches no farther than a quarter of the screen. */
    const s16 players = is_mirror_view() ? 4 : player_count;
    view.radius = lambo_scene_radius(visibility_radius(race_circuit, players), race_circuit, players);
    view.segment_limit = lambo_scene_cone(segment_cone);
    view.point_limit = lambo_scene_cone(point_cone);
    camera_segment = camera_segments[viewport];
    drawn_segments[drawn_count] = camera_segment;
    drawn_count += 1;
    track_segments = (TrackSegment *)vehicles[object].model;
    view.x = camera_x[viewport] - (camera_forward_x[viewport] * view_origin_back_x);
    view.z = camera_z[viewport] - (camera_forward_z[viewport] * view_origin_back_z);
    draw_track_segment(camera_segment);
    counter = 0;
    do {
        candidate_segment = (s16)lambo_scene_row_entry(
            visibility_rows[camera_segment].segment[counter],
            counter);
        if (candidate_segment >= 0) {
            test_segment(&view);
            if ((in_view != 0) || lambo_scene_near_row()) {
                draw_track_segment(candidate_segment);
                drawn_segments[lambo_scene_drawn_slot((u32)(s32)drawn_count)] = candidate_segment;
                drawn_count += 1;
            }
        }
        counter += 1;
    } while (lambo_scene_row_more(counter < VISIBLE_SEGMENTS, counter) && !is_mirror_full());
    drawn_segments[lambo_scene_drawn_slot((u32)(s32)drawn_count)] = NO_SEGMENT;
}

/* The next matrix of a part. The part's first one keeps the object's. */
ALWAYS_INLINE void use_part_matrix(s16 earlier_flags) {
    if (!(part_flags & earlier_flags) && (part_flags & PART_PUSH)) {
        use_next_matrix(PUSH_MATRIX);
    } else {
        use_next_matrix(MULTIPLY_MATRIX);
    }
}

ALWAYS_INLINE void place_part(void) {
    if (part_flags & PART_MOVE) {
        Part *part = &parts[part_index];
        make_move_matrix(scene_matrix(matrix_index), (f32)part->offset_x, (f32)part->height, (f32)part->offset_z);
        use_part_matrix(0);
        make_turn_matrix(scene_matrix(matrix_index), (f32)parts[part_index].tilt_angle, 1.0f, 0.0f, 0.0f);
        use_part_matrix(PART_MOVE);
    }
    if (part_flags & PART_STEER) {
        make_turn_matrix(scene_matrix(matrix_index), (f32)parts[part_index].steer_angle, 0.0f, 1.0f, 0.0f);
        use_part_matrix(PART_MOVE);
    }
    if (part_flags & PART_ROLL) {
        make_turn_matrix(scene_matrix(matrix_index), (f32)parts[part_index].roll_angle, 0.0f, 0.0f, 1.0f);
        use_part_matrix(PART_MOVE | PART_STEER);
    }
}

/* A part with several degrees of detail uses the car's, if it has one. In the
 * demo the followed car always has full detail. */
ALWAYS_INLINE void draw_part_model(void) {
    if (!(part_flags & PART_DETAIL)) {
        GFX(RUN_LIST, parts[part_index].mesh);
        return;
    }
    detail_model = (DetailModel *)parts[part_index].mesh;
    if (detail_level != NO_DETAIL) {
        if ((race_mode == MODE_DEMO) && (vehicle_of_channel[1] == parts[part_index].object)) {
            GFX(RUN_LIST, detail_model->lists[0]);
        } else {
            GFX(RUN_LIST, detail_model->lists[detail_level]);
        }
    } else if (detail_model_in_sight()) {
        find_detail(&counter);
        GFX(RUN_LIST, detail_model->lists[counter]);
    }
    if (object_flags & OBJECT_AT_PARENT) {
        lambo_scene_spray((u16)row);
    }
}

/* Step 8: the parts attached to the object. */
ALWAYS_INLINE void draw_parts(s16 object) {
    s32 drawn = 0;
    /* A car's fifth part is its brake lamp, which comes and goes. */
    const s32 lamp_from = object_flags & CAR_IN_RACE ? WHEELS : PART_SLOTS;
    part_index = vehicles[object].first_part;
    while (part_index != NO_OBJECT) {
        const Part *part = &parts[part_index];
        if (drawn++ == lamp_from) lambo_scene_lamp_begin((u16)object);
        GFX(SET_PRIMITIVE_COLOR,
            (u32)part->color[3] | ((u32)part->color[0] << 24) | ((u32)part->color[1] << 16) | ((u32)part->color[2] << 8));
        part_flags = (s16)parts[part_index].flags;
        place_part();
        if (!(part_flags & PART_HIDDEN)) draw_part_model();
        if (part_flags & PART_POP) GFX(POP_MATRIX, 0);
        part_index = parts[part_index].next_part;
    }
    if (drawn > lamp_from) lambo_scene_object_end();
}

ALWAYS_INLINE void draw_object(s16 object) {
    s16 hidden;
    object_flags = (s16)vehicles[object].flags;
    const s16 root = object_flags & OBJECT_ATTACHED ? vehicles[object].parent_object : object;
    detail_bias = detail_bias_by_players[player_count];
    if ((race_phase != PHASE_MENUS) && (vehicle_of_channel[viewport] != root)) {
        detail_bias += 1;
    }
    find_hidden(object, &hidden);
    /* The update clears these flags where the main view did not draw the track, and
     * the mirror looks the other way. */
    if ((!(object_flags & (OBJECT_FIXED | OBJECT_MOVING)) && !is_mirror_view()) || (hidden != 0)) {
        vehicles[object].matrix = NO_MATRIX;
        return;
    }
    select_lights(object, root);
    if (object_flags & OBJECT_AT_PARENT) {
        use_parent_matrices(object);
    } else {
        make_object_matrices(object);
    }
    if (object_flags & OBJECT_MATRICES) load_shadow_vertices(object, &hidden);
    measure_distance(object);
    draw_own_model(object, &hidden);
    if (object_flags & OBJECT_REFLECTION) load_reflection(object);
    if (object_flags & (OBJECT_REFLECTION | OBJECT_TEXTURE_WINDOW)) set_texture_window(object);
    if (object_flags & OBJECT_TRACK) draw_track(object);
    if (hidden == 0) draw_parts(object);
}

__attribute__((section(".recomp_patch")))
void draw_scene(s16 object) {
    lambo_scene_begin();
    while (object != NO_OBJECT && !is_mirror_full()) {
        lambo_scene_object_begin((u16)object);
        draw_object(object);
        lambo_scene_object_end();
        object = vehicles[object].previous_object;
    }
    lambo_scene_end();
}
