#include "display_list.h"
#include "native_ticks.h"
#include "pit_state.h"

/* Recovered USA pit scene: places the scene, reads the pads and draws every
 * animated figure of the pit crew. Game thread.
 *   place_pit_scene  runtime 0x80070548  place the scene and draw it
 *   draw_pit_stop_frame  runtime 0x80070AB8  one player's pit stop, one frame
 *   draw_pit_car_lift  runtime 0x800703F8  the figure that lifts the car
 *   draw_pit_refuelling  runtime 0x8006BE74  refuelling
 *   draw_pit_front_crew  runtime 0x8006C2C8  crew of a wheel, stations 1 and 2
 *   draw_pit_rear_crew  runtime 0x8006CE84  crew of a wheel, stations 3 and 4
 *   draw_pit_third_man, draw_pit_fourth_man  runtime 0x8006DA30, 0x8006DD68
 *     two more crew members, only with one player
 *   multiply_fixed_matrices  runtime 0x800722F8  product of two fixed-point matrices
 * Evidence and contracts: docs/pit-scene-source.md. */

#define pop_matrix() draw_command(POP_MATRIX, 0)
#define draw_mesh(address) draw_command(RUN_LIST, address)

#define MATRIX_SIZE 64
#define FRAME_BUFFERS 2
#define MATRICES_PER_JOINT 3

/* One animated figure or tool. The addresses are those of player 0. The other
 * player's matrices, poses, keys and actor follow them; the rest is shared. */
typedef struct {
    u32 matrices, pose, saved;
    u32 joints, keys, meshes, turns, actor;
    u8 joint_count, key_count;
    u8 saved_poses;
} Figure;

/* The matrices of both players' two frames come first, then the poses. */
#define POSE(matrices, joints) ((matrices) + 2u * FRAME_BUFFERS * MATRICES_PER_JOINT * (joints) * MATRIX_SIZE)
#define SAVED(pose, joints) ((pose) + 2u * (joints) * MATRIX_SIZE)
#define FIGURE_AT(matrices, pose, saved, data, joints, keys, saved_poses, sides, side) \
    {matrices, pose, saved, FIGURE_JOINTS(data, joints), FIGURE_KEYS(data, joints, keys, side), data, \
     FIGURE_TURNS(data, joints), FIGURE_ACTORS(data, joints, keys, sides, side), joints, keys, saved_poses}
#define FIGURE(matrices, data, joints, keys, saved_poses, sides, side) \
    FIGURE_AT(matrices, POSE(matrices, joints), SAVED(POSE(matrices, joints), joints), data, joints, keys, \
              saved_poses, sides, side)

/* Moves a figure to its next frame and draws it; see pit_crew.c. */
void draw_pit_figure(u32 matrices, u32 pose, u32 saved, u32 joints, u32 keys, u32 meshes, u32 turns,
                   u32 actor, s32 player);

static void draw_figure(const Figure *figure, s32 frame, u32 player) {
    const u32 pose_size = figure->joint_count * MATRIX_SIZE;
    const u32 frame_size = pose_size * MATRICES_PER_JOINT;
    draw_pit_figure(figure->matrices + player * FRAME_BUFFERS * frame_size + (u32)frame * frame_size,
                  figure->pose + player * pose_size,
                  figure->saved + player * figure->saved_poses * pose_size,
                  figure->joints, figure->keys + player * figure->key_count * sizeof(Key),
                  figure->meshes, figure->turns, figure->actor + player * sizeof(Actor), (s32)player);
}

/* The working matrices of each figure, in RAM; docs/pit-scene-source.md. */
#define THIRD_OBJECT_MATRICES 0x8020fdb0u
#define FUEL_MAN_MATRICES 0x802101b0u
#define REAR_FAR_WHEEL_2_MATRICES 0x80214530u
#define REAR_NEAR_WHEEL_2_MATRICES 0x80214930u
#define FRONT_FAR_WHEEL_2_MATRICES 0x80214d30u
#define FRONT_NEAR_WHEEL_2_MATRICES 0x80215130u
#define REAR_FAR_WHEEL_1_MATRICES 0x80215530u
#define REAR_NEAR_WHEEL_1_MATRICES 0x80215930u
#define FRONT_FAR_WHEEL_1_MATRICES 0x80215d30u
#define FRONT_NEAR_WHEEL_1_MATRICES 0x80216130u
#define REAR_FAR_OBJECT_MATRICES 0x80216638u
#define REAR_NEAR_OBJECT_MATRICES 0x80216a38u
#define FRONT_FAR_OBJECT_MATRICES 0x80216e38u
#define FRONT_NEAR_OBJECT_MATRICES 0x80217238u
#define REAR_FAR_CREW_MATRICES 0x80217638u
#define REAR_NEAR_CREW_MATRICES 0x8021b238u
#define FRONT_FAR_CREW_MATRICES 0x8021ee38u
#define FRONT_NEAR_CREW_MATRICES 0x80222a38u
#define FUEL_HOSE_MATRICES 0x80226638u
#define FOURTH_MAN_MATRICES 0x8022a0b8u
#define THIRD_MAN_MATRICES 0x8022dcb8u
#define FOURTH_OBJECT_MATRICES 0x802318b8u
/* Data of the figures that only this file uses. */
#define THIRD_MAN 0x8020c288u
#define THIRD_OBJECT 0x80208dd4u
#define FOURTH_MAN 0x80209f3cu
#define FOURTH_OBJECT 0x80209748u

/* Refuelling. pit_stop.c moves both on when the player fills up. */
static const Figure fuel_hose = FIGURE(FUEL_HOSE_MATRICES, FUEL_HOSE, FUEL_HOSE_JOINTS, FUEL_HOSE_KEYS, 2, 1, 0);
static const Figure fuel_man = FIGURE(FUEL_MAN_MATRICES, FUEL_MAN, FUEL_MAN_JOINTS, FUEL_MAN_KEYS, 2, 1, 0);

/* A wheel's crew: one member, the two loose wheels and one more object, for
 * each side of the car. The same models play another script on each side. */
#define CREW 4
#define SAVED_POSE_SLIP 8       /* the original keeps the pose of this one a little further on */
#define FRONT_OBJECT 0x80208050u
#define REAR_CREW 0x801fde54u
#define REAR_OBJECT 0x80202a18u
static const Figure front_crew[2][CREW] = {
    [NEAR_SIDE] = {
        FIGURE(FRONT_NEAR_CREW_MATRICES, FRONT_CREW, FRONT_CREW_JOINTS, FRONT_CREW_KEYS, 1, 2, NEAR_SIDE),
        FIGURE_AT(FRONT_NEAR_WHEEL_1_MATRICES, POSE(FRONT_NEAR_WHEEL_1_MATRICES, 1), SAVED(POSE(FRONT_NEAR_WHEEL_1_MATRICES, 1), 1) + SAVED_POSE_SLIP,
                  FRONT_WHEEL_1, 1, FRONT_WHEEL_1_KEYS, 1, 2, NEAR_SIDE),
        FIGURE(FRONT_NEAR_WHEEL_2_MATRICES, FRONT_WHEEL_2, 1, FRONT_WHEEL_2_KEYS, 1, 2, NEAR_SIDE),
        FIGURE(FRONT_NEAR_OBJECT_MATRICES, FRONT_OBJECT, 1, 30, 1, 2, NEAR_SIDE),
    },
    [FAR_SIDE] = {
        FIGURE(FRONT_FAR_CREW_MATRICES, FRONT_CREW, FRONT_CREW_JOINTS, FRONT_CREW_KEYS, 1, 2, FAR_SIDE),
        FIGURE(FRONT_FAR_WHEEL_1_MATRICES, FRONT_WHEEL_1, 1, FRONT_WHEEL_1_KEYS, 1, 2, FAR_SIDE),
        FIGURE(FRONT_FAR_WHEEL_2_MATRICES, FRONT_WHEEL_2, 1, FRONT_WHEEL_2_KEYS, 1, 2, FAR_SIDE),
        FIGURE(FRONT_FAR_OBJECT_MATRICES, FRONT_OBJECT, 1, 30, 1, 2, FAR_SIDE),
    }};
static const Figure rear_crew[2][CREW] = {
    [NEAR_SIDE] = {
        FIGURE(REAR_NEAR_CREW_MATRICES, REAR_CREW, 15, 44, 1, 2, NEAR_SIDE),
        FIGURE(REAR_NEAR_WHEEL_1_MATRICES, REAR_WHEEL_1, 1, REAR_WHEEL_1_KEYS, 1, 2, NEAR_SIDE),
        FIGURE(REAR_NEAR_WHEEL_2_MATRICES, REAR_WHEEL_2, 1, REAR_WHEEL_2_KEYS, 1, 2, NEAR_SIDE),
        FIGURE(REAR_NEAR_OBJECT_MATRICES, REAR_OBJECT, 1, 35, 1, 2, NEAR_SIDE),
    },
    [FAR_SIDE] = {
        FIGURE(REAR_FAR_CREW_MATRICES, REAR_CREW, 15, 44, 1, 2, FAR_SIDE),
        FIGURE(REAR_FAR_WHEEL_1_MATRICES, REAR_WHEEL_1, 1, REAR_WHEEL_1_KEYS, 1, 2, FAR_SIDE),
        FIGURE(REAR_FAR_WHEEL_2_MATRICES, REAR_WHEEL_2, 1, REAR_WHEEL_2_KEYS, 1, 2, FAR_SIDE),
        FIGURE(REAR_FAR_OBJECT_MATRICES, REAR_OBJECT, 1, 35, 1, 2, FAR_SIDE),
    }};

/* Two crew members of the single-player scene, each with one object. */
#define FOURTH_OBJECT_POSE 0x8020fcb0u          /* not after its matrices */
static const Figure third_man = FIGURE(THIRD_MAN_MATRICES, THIRD_MAN, 15, 37, 1, 1, 0);
static const Figure third_object = FIGURE(THIRD_OBJECT_MATRICES, THIRD_OBJECT, 1, 37, 1, 1, 0);
static const Figure fourth_man = FIGURE(FOURTH_MAN_MATRICES, FOURTH_MAN, 15, 31, 1, 1, 0);
static const Figure fourth_object =
    FIGURE_AT(FOURTH_OBJECT_MATRICES, FOURTH_OBJECT_POSE, SAVED(FOURTH_OBJECT_POSE, 1), FOURTH_OBJECT, 1, 31, 1, 1, 0);

/* pit_crew.c keeps the height of this one for each player. It has one turn more
 * than the others, so its keys start later. */
#define LIFT 0x8020ec94u
static const Figure lift = {
    PIT_LIFT_MATRICES, POSE(PIT_LIFT_MATRICES, 1), SAVED(POSE(PIT_LIFT_MATRICES, 1), 1), FIGURE_JOINTS(LIFT, 1),
    LIFT_SCRIPT, LIFT, FIGURE_TURNS(LIFT, 1), LIFT_SCRIPT + 2 * LIFT_KEYS * sizeof(Key), 1, LIFT_KEYS, 1};

typedef struct {
    f32 x, y, z;
} Place;
#define place_at(address) ((const Place *)(address))
#define fuel_hose_place place_at(0x8020fbecu)
#define fuel_man_place place_at(0x8020fbf8u)
#define third_object_place place_at(0x8020fc04u)
#define third_man_place place_at(0x8020fc10u)

static void push_translation(f32 x, f32 y, f32 z) {
    make_move_matrix(matrix_at(matrix_index), x, y, z);
    add_matrix(PUSH_MATRIX);
}

static void draw_figure_at(const Place *place, const Figure *figure, s32 frame, u32 player) {
    push_translation(place->x, place->y, place->z);
    draw_figure(figure, frame, player);
    pop_matrix();
}

/* A mesh that stands still beside the car. */
#define STANDING_MESH 0x801f2d10u

__attribute__((noinline, section(".recomp_patch")))
void draw_pit_refuelling(s32 frame, s32 player) {
    draw_figure_at(fuel_hose_place, &fuel_hose, frame, (u8)player);
    draw_figure_at(fuel_man_place, &fuel_man, frame, (u8)player);
    push_translation(-318.0f, 41.0f, 8.0f);
    draw_mesh(STANDING_MESH);
    pop_matrix();
}

/* The caller has pushed the place of the wheel, and pops it. Each figure
 * multiplies into its own copy of it. */
static void draw_crew(const Figure *crew, s32 frame, u32 player) {
    for (s32 i = 1; i < CREW; ++i) draw_command(PUSH_MATRIX, rsp_address(IDENTITY_MATRIX));
    for (s32 i = 0; i < CREW; ++i) {
        if (i != 0) pop_matrix();
        draw_figure(&crew[i], frame, player);
    }
}

__attribute__((noinline, section(".recomp_patch")))
void draw_pit_front_crew(s32 frame, s32 far_side, s32 player) {
    draw_crew(front_crew[far_side != 0 ? FAR_SIDE : NEAR_SIDE], frame, (u8)player);
}

__attribute__((noinline, section(".recomp_patch")))
void draw_pit_rear_crew(s32 frame, s32 far_side, s32 player) {
    draw_crew(rear_crew[far_side != 0 ? FAR_SIDE : NEAR_SIDE], frame, (u8)player);
}

__attribute__((noinline, section(".recomp_patch")))
void draw_pit_third_man(s32 frame, s32 player) {
    draw_figure_at(third_man_place, &third_man, frame, (u8)player);
    draw_figure_at(third_object_place, &third_object, frame, (u8)player);
}

__attribute__((noinline, section(".recomp_patch")))
void draw_pit_fourth_man(s32 frame, s32 player) {
    /* Both stand at the origin and share its matrix. */
    make_move_matrix(matrix_at(matrix_index), 0.0f, 0.0f, 0.0f);
    draw_command(PUSH_MATRIX, matrix_physical(matrix_index));
    draw_figure(&fourth_man, frame, (u8)player);
    pop_matrix();
    add_matrix(PUSH_MATRIX);
    draw_figure(&fourth_object, frame, (u8)player);
    pop_matrix();
}

__attribute__((noinline, section(".recomp_patch")))
void draw_pit_car_lift(s32 frame, s32 player) {
    draw_command(PUSH_MATRIX, rsp_address(IDENTITY_MATRIX));
    draw_figure(&lift, frame, (u8)player);
    pop_matrix();
}

#define previous_buttons(player) U16_AT(0x80229c9cu + (player) * 2)

void handle_pit_stop(s32 stick_x, s32 stick_y, s32 buttons, s32 last_buttons, s32 player);
void draw_pit_station_2(s32 frame, s32 player);      /* wheel stations; see pit_wheels.c */
void draw_pit_station_1(s32 frame, s32 player);
void draw_pit_station_3(s32 frame, s32 player);
void draw_pit_station_4(s32 frame, s32 player);

__attribute__((noinline, section(".recomp_patch")))
void draw_pit_stop_frame(s32 frame, s32 player_argument) {
    const u32 player = (u8)player_argument;
    if (pause_menu == 0 && is_last_tick()) {
        const Pad *const pad = &controller_pads[player];
        handle_pit_stop(pad->stick_x, pad->stick_y, pad->buttons, previous_buttons(player), (s32)player);
        previous_buttons(player) = pad->buttons;
    }
    draw_pit_car_lift(frame, (s32)player);
    draw_pit_refuelling(frame, (s32)player);
    if (player_count == 1) {
        draw_pit_third_man(frame, (s32)player);
        draw_pit_fourth_man(frame, (s32)player);
    }
    draw_pit_station_3(frame, (s32)player);
    draw_pit_station_4(frame, (s32)player);
    draw_pit_station_2(frame, (s32)player);
    draw_pit_station_1(frame, (s32)player);
    if (is_last_tick()) pit_restart[player] = 0;
}

/* The RSP's matrix: 16.16 numbers, all upper halves first. */
typedef struct {
    s16 whole[4][4];
    u16 fraction[4][4];
} FixedMatrix;
_Static_assert(sizeof(FixedMatrix) == MATRIX_SIZE, "FixedMatrix size");

/* Fixed-point scratch shared with the scene builder. */

static f32 hundredth(f32 value) {
    return (f32)((f64)value * 0.01);
}

/* A turn about the vertical axis. */
static void set_heading_matrix(FixedMatrix *matrix, f32 sine_value, f32 cosine_value) {
    fixed_value = (s32)(sine_value * 65536.0f);
    fixed_sin_high = (s16)(fixed_value >> 16);
    fixed_sin_low = (u16)fixed_value;
    fixed_value = (s32)(0u - (u32)fixed_value);
    fixed_negative_high = (s16)(fixed_value >> 16);
    fixed_negative_low = (u16)fixed_value;
    fixed_value = (s32)(cosine_value * 65536.0f);
    fixed_cos_high = (s16)(fixed_value >> 16);
    fixed_cos_low = (u16)fixed_value;

    for (s32 i = 0; i < 4; ++i) {
        for (s32 j = 0; j < 4; ++j) {
            matrix->whole[i][j] = i == j;
            matrix->fraction[i][j] = 0;
        }
    }
    matrix->whole[0][0] = matrix->whole[2][2] = fixed_cos_high;
    matrix->whole[2][0] = fixed_sin_high;
    matrix->whole[0][2] = fixed_negative_high;
    matrix->fraction[0][0] = matrix->fraction[2][2] = fixed_cos_low;
    matrix->fraction[2][0] = fixed_sin_low;
    matrix->fraction[0][2] = fixed_negative_low;
}

__attribute__((noinline, section(".recomp_patch")))
void place_pit_scene(f32 x, f32 y, f32 z, f32 sine_value, f32 cosine_value, s32 player) {
    make_move_matrix(matrix_at(matrix_index), hundredth(x), hundredth(y), hundredth(z));
    add_matrix(PUSH_LOAD_MATRIX);
    draw_command(MULTIPLY_MATRIX, rsp_address(WORLD_SCALE_MATRIX));
    set_heading_matrix((FixedMatrix *)matrix_at(matrix_index), sine_value, cosine_value);
    add_matrix(MULTIPLY_MATRIX);
    draw_pit_stop_frame(task_index, (u8)player);
}

/* The game's constant for 1/65536 is slightly large. */
#define FIXED_UNIT 1.5259e-05

static void to_floats(f32 *values, const FixedMatrix *matrix) {
    for (s32 i = 0; i < 16; ++i) {
        const s32 fixed = (s32)((u32)matrix->whole[0][i] << 16) | matrix->fraction[0][i];
        values[i] = (f32)((f64)(f32)fixed * FIXED_UNIT);
    }
}

/* target = pose * turn. The target may be either of them. */
__attribute__((noinline, section(".recomp_patch")))
void multiply_fixed_matrices(const FixedMatrix *turn, const FixedMatrix *pose, FixedMatrix *target) {
    f32 a[16], b[16], product[16];
    to_floats(b, turn);
    to_floats(a, pose);
    for (s32 column = 0; column < 4; ++column) {
        for (s32 i = 0; i < 16; i += 4) {
            f32 sum = a[i] * b[column];
            for (s32 k = 1; k < 4; ++k) sum += b[column + k * 4] * a[i + k];
            product[i + column] = sum;
        }
    }
    for (s32 i = 0; i < 16; ++i) {
        const s32 fixed = (s32)(product[i] * 65536.0f);
        target->fraction[0][i] = (u16)fixed;
        target->whole[0][i] = (s16)(fixed >> 16);
    }
}
