#include "display_list.h"

/* Recovered USA pit scene: places the scene, reads the pads and draws every
 * animated figure of the pit crew. Game thread.
 *   func_80071148  runtime 0x80070548  place the scene and draw it
 *   func_800716B8  runtime 0x80070AB8  one player's pit stop, one frame
 *   func_80070FF8  runtime 0x800703F8  the figure that lifts the car
 *   func_8006CA74  runtime 0x8006BE74  refuelling
 *   func_8006CEC8  runtime 0x8006C2C8  crew of a wheel, stations 1 and 2
 *   func_8006DA84  runtime 0x8006CE84  crew of a wheel, stations 3 and 4
 *   func_8006E630, func_8006E968  runtime 0x8006DA30, 0x8006DD68
 *     two more crew members, only with one player
 *   func_80072EF8  runtime 0x800722F8  product of two fixed-point matrices
 * Evidence and contracts: docs/pit-scene-source.md. */

#define IDENTITY_MATRIX 0x800a2c00u
#define WORLD_SCALE_MATRIX 0x800a2cc0u
#define frame_buffer S16_AT(0x8008c184u)
#define pop_matrix() draw_command(0xbd000000u, 0)
#define draw_mesh(address) draw_command(0x06000000u, address)

#define MATRIX_SIZE 64
#define FRAME_BUFFERS 2
#define MATRICES_PER_JOINT 3
#define KEY_SIZE 24
#define ACTOR_SIZE 24

/* One animated figure or tool. The addresses are those of player 0. The other
 * player's matrices, poses, keys and actor follow them; the rest is shared. */
typedef struct {
    u32 matrices, pose, saved;
    u32 joints, keys, meshes, turns, actor;
    u8 joint_count, key_count;
    u8 saved_poses;
} Figure;

/* Moves a figure to its next frame and draws it; see pit_crew.c. */
void func_80071A10(u32 matrices, u32 pose, u32 saved, u32 joints, u32 keys, u32 meshes, u32 turns,
                   u32 actor, s32 player);

static void draw_figure(const Figure *figure, s32 frame, u32 player) {
    const u32 pose_size = figure->joint_count * MATRIX_SIZE;
    const u32 frame_size = pose_size * MATRICES_PER_JOINT;
    func_80071A10(figure->matrices + player * FRAME_BUFFERS * frame_size + (u32)frame * frame_size,
                  figure->pose + player * pose_size,
                  figure->saved + player * figure->saved_poses * pose_size,
                  figure->joints, figure->keys + player * figure->key_count * KEY_SIZE,
                  figure->meshes, figure->turns, figure->actor + player * ACTOR_SIZE, (s32)player);
}

/* Refuelling. pit_stop.c advances these two as animations b and a. */
static const Figure fuel_hose = {
    0x80226638u, 0x80228a38u, 0x80229038u, 0x801fbd54u, 0x801fd794u, 0x801fbd24u, 0x801fbe14u, 0x801fde24u, 12, 35, 2};
static const Figure fuel_man = {
    0x802101b0u, 0x80212eb0u, 0x80213630u, 0x801f9114u, 0x801fb5a4u, 0x801f90d8u, 0x801f9204u, 0x801fbcf4u, 15, 39, 2};

/* A wheel's crew: one member and three objects, for each side of the car. */
#define CREW 4
static const Figure front_crew[2][CREW] = {
    {
        {0x80222a38u, 0x80225738u, 0x80225eb8u, 0x80203a08u, 0x80206948u, 0x802039ccu, 0x80203af8u, 0x80207158u, 15, 42, 1},
        {0x80216130u, 0x80216430u, 0x802164b8u, 0x8020718cu, 0x8020760cu, 0x80207188u, 0x8020719cu, 0x8020799cu, 1, 18, 1},
        {0x80215130u, 0x80215430u, 0x802154b0u, 0x802079d0u, 0x80207d50u, 0x802079ccu, 0x802079e0u, 0x80208020u, 1, 14, 1},
        {0x80217238u, 0x80217538u, 0x802175b8u, 0x80208054u, 0x802087d4u, 0x80208050u, 0x80208064u, 0x80208da4u, 1, 30, 1},
    }, {
        {0x8021ee38u, 0x80221b38u, 0x802222b8u, 0x80203a08u, 0x80206168u, 0x802039ccu, 0x80203af8u, 0x80207128u, 15, 42, 1},
        {0x80215d30u, 0x80216030u, 0x802160b0u, 0x8020718cu, 0x802072acu, 0x80207188u, 0x8020719cu, 0x8020796cu, 1, 18, 1},
        {0x80214d30u, 0x80215030u, 0x802150b0u, 0x802079d0u, 0x80207ab0u, 0x802079ccu, 0x802079e0u, 0x80207ff0u, 1, 14, 1},
        {0x80216e38u, 0x80217138u, 0x802171b8u, 0x80208054u, 0x80208234u, 0x80208050u, 0x80208064u, 0x80208d74u, 1, 30, 1},
    }};
static const Figure rear_crew[2][CREW] = {
    {
        {0x8021b238u, 0x8021df38u, 0x8021e6b8u, 0x801fde90u, 0x80201010u, 0x801fde54u, 0x801fdf80u, 0x80201880u, 15, 44, 1},
        {0x80215930u, 0x80215c30u, 0x80215cb0u, 0x802018b4u, 0x80201db4u, 0x802018b0u, 0x802018c4u, 0x802021a4u, 1, 20, 1},
        {0x80214930u, 0x80214c30u, 0x80214cb0u, 0x802021d8u, 0x80202658u, 0x802021d4u, 0x802021e8u, 0x802029e8u, 1, 18, 1},
        {0x80216a38u, 0x80216d38u, 0x80216db8u, 0x80202a1cu, 0x802032dcu, 0x80202a18u, 0x80202a2cu, 0x8020399cu, 1, 35, 1},
    }, {
        {0x80217638u, 0x8021a338u, 0x8021aab8u, 0x801fde90u, 0x802007d0u, 0x801fde54u, 0x801fdf80u, 0x80201850u, 15, 44, 1},
        {0x80215530u, 0x80215830u, 0x802158b0u, 0x802018b4u, 0x802019f4u, 0x802018b0u, 0x802018c4u, 0x80202174u, 1, 20, 1},
        {0x80214530u, 0x80214830u, 0x802148b0u, 0x802021d8u, 0x802022f8u, 0x802021d4u, 0x802021e8u, 0x802029b8u, 1, 18, 1},
        {0x80216638u, 0x80216938u, 0x802169b8u, 0x80202a1cu, 0x80202c4cu, 0x80202a18u, 0x80202a2cu, 0x8020396cu, 1, 35, 1},
    }};

/* Two crew members of the single-player scene, each with one object. */
static const Figure third_man = {
    0x8022dcb8u, 0x802309b8u, 0x80231138u, 0x8020c2c4u, 0x8020e574u, 0x8020c288u, 0x8020c3b4u, 0x8020ec64u, 15, 37, 1};
static const Figure third_object = {
    0x8020fdb0u, 0x802100b0u, 0x80210130u, 0x80208dd8u, 0x80209028u, 0x80208dd4u, 0x80208de8u, 0x80209718u, 1, 37, 1};
static const Figure fourth_man = {
    0x8022a0b8u, 0x8022cdb8u, 0x8022d538u, 0x80209f78u, 0x8020bc88u, 0x80209f3cu, 0x8020a068u, 0x8020c258u, 15, 31, 1};
static const Figure fourth_object = {
    0x802318b8u, 0x8020fcb0u, 0x8020fd30u, 0x8020974cu, 0x8020993cu, 0x80209748u, 0x8020975cu, 0x80209f0cu, 1, 31, 1};

/* Its script is the one whose height pit_crew.c keeps for each player. */
static const Figure lift = {
    0x80229cb8u, 0x80229fb8u, 0x8022a038u, 0x8020ec98u, 0x8020ef18u, 0x8020ec94u, 0x8020eca8u, 0x8020f668u, 1, 39, 1};

typedef struct {
    f32 x, y, z;
} Place;
#define place_at(address) ((const Place *)(address))
#define fuel_hose_place place_at(0x8020fbecu)
#define fuel_man_place place_at(0x8020fbf8u)
#define third_object_place place_at(0x8020fc04u)
#define third_man_place place_at(0x8020fc10u)

static void push_translation(f32 x, f32 y, f32 z) {
    func_80075278(matrix_at(matrix_index), x, y, z);
    add_matrix(PUSH_MATRIX);
}

static void draw_figure_at(const Place *place, const Figure *figure, s32 frame, u32 player) {
    push_translation(place->x, place->y, place->z);
    draw_figure(figure, frame, player);
    pop_matrix();
}

__attribute__((noinline, section(".recomp_patch")))
void func_8006CA74(s32 frame, s32 player) {
    draw_figure_at(fuel_hose_place, &fuel_hose, frame, (u8)player);
    draw_figure_at(fuel_man_place, &fuel_man, frame, (u8)player);
    push_translation(-318.0f, 41.0f, 8.0f);
    draw_mesh(0x801f2d10u);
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
void func_8006CEC8(s32 frame, s32 far_side, s32 player) {
    draw_crew(front_crew[far_side != 0], frame, (u8)player);
}

__attribute__((noinline, section(".recomp_patch")))
void func_8006DA84(s32 frame, s32 far_side, s32 player) {
    draw_crew(rear_crew[far_side != 0], frame, (u8)player);
}

__attribute__((noinline, section(".recomp_patch")))
void func_8006E630(s32 frame, s32 player) {
    draw_figure_at(third_man_place, &third_man, frame, (u8)player);
    draw_figure_at(third_object_place, &third_object, frame, (u8)player);
}

__attribute__((noinline, section(".recomp_patch")))
void func_8006E968(s32 frame, s32 player) {
    /* Both stand at the origin and share its matrix. */
    func_80075278(matrix_at(matrix_index), 0.0f, 0.0f, 0.0f);
    draw_command(PUSH_MATRIX, matrix_physical(matrix_index));
    draw_figure(&fourth_man, frame, (u8)player);
    pop_matrix();
    add_matrix(PUSH_MATRIX);
    draw_figure(&fourth_object, frame, (u8)player);
    pop_matrix();
}

__attribute__((noinline, section(".recomp_patch")))
void func_80070FF8(s32 frame, s32 player) {
    draw_command(PUSH_MATRIX, rsp_address(IDENTITY_MATRIX));
    draw_figure(&lift, frame, (u8)player);
    pop_matrix();
}

typedef struct {
    u16 buttons;
    s8 stick_x, stick_y;
    u8 unknown_04[2];
} Pad;
#define pads ((const Pad *)0x800a39e0u)
#define previous_buttons(player) U16_AT(0x80229c9cu + (player) * 2)
#define pit_restart(player) U8_AT(0x8020fbccu + (player))   /* pit_crew.c starts all scripts over */

void func_8006B470(s32 stick_x, s32 stick_y, s32 buttons, s32 last_buttons, s32 player);
void func_8006D6C0(s32 frame, s32 player);      /* wheel stations; see pit_wheels.c */
void func_8006D8A4(s32 frame, s32 player);
void func_8006E26C(s32 frame, s32 player);
void func_8006E450(s32 frame, s32 player);

__attribute__((noinline, section(".recomp_patch")))
void func_800716B8(s32 frame, s32 player_argument) {
    const u32 player = (u8)player_argument;
    if (pause_menu == 0) {
        const Pad *const pad = &pads[player];
        func_8006B470(pad->stick_x, pad->stick_y, pad->buttons, previous_buttons(player), (s32)player);
        previous_buttons(player) = pad->buttons;
    }
    func_80070FF8(frame, (s32)player);
    func_8006CA74(frame, (s32)player);
    if (player_count == 1) {
        func_8006E630(frame, (s32)player);
        func_8006E968(frame, (s32)player);
    }
    func_8006E26C(frame, (s32)player);
    func_8006E450(frame, (s32)player);
    func_8006D6C0(frame, (s32)player);
    func_8006D8A4(frame, (s32)player);
    pit_restart(player) = 0;
}

/* The RSP's matrix: 16.16 numbers, all upper halves first. */
typedef struct {
    s16 whole[4][4];
    u16 fraction[4][4];
} FixedMatrix;
_Static_assert(sizeof(FixedMatrix) == MATRIX_SIZE, "FixedMatrix size");

/* Fixed-point scratch shared with the scene builder. */
#define fixed_value S32_AT(0x800ce7e0u)
#define fixed_sine_whole S16_AT(0x800ce7aeu)
#define fixed_sine_fraction U16_AT(0x800ce7b6u)
#define fixed_cosine_whole S16_AT(0x800ce7b2u)
#define fixed_cosine_fraction U16_AT(0x800ce7bau)
#define fixed_negative_whole S16_AT(0x800ce7f4u)
#define fixed_negative_fraction U16_AT(0x800ce800u)

static f32 hundredth(f32 value) {
    return (f32)((f64)value * 0.01);
}

/* A turn about the vertical axis. */
static void set_heading_matrix(FixedMatrix *matrix, f32 sine_value, f32 cosine_value) {
    fixed_value = (s32)(sine_value * 65536.0f);
    fixed_sine_whole = (s16)(fixed_value >> 16);
    fixed_sine_fraction = (u16)fixed_value;
    fixed_value = (s32)(0u - (u32)fixed_value);
    fixed_negative_whole = (s16)(fixed_value >> 16);
    fixed_negative_fraction = (u16)fixed_value;
    fixed_value = (s32)(cosine_value * 65536.0f);
    fixed_cosine_whole = (s16)(fixed_value >> 16);
    fixed_cosine_fraction = (u16)fixed_value;

    for (s32 i = 0; i < 4; ++i) {
        for (s32 j = 0; j < 4; ++j) {
            matrix->whole[i][j] = i == j;
            matrix->fraction[i][j] = 0;
        }
    }
    matrix->whole[0][0] = matrix->whole[2][2] = fixed_cosine_whole;
    matrix->whole[2][0] = fixed_sine_whole;
    matrix->whole[0][2] = fixed_negative_whole;
    matrix->fraction[0][0] = matrix->fraction[2][2] = fixed_cosine_fraction;
    matrix->fraction[2][0] = fixed_sine_fraction;
    matrix->fraction[0][2] = fixed_negative_fraction;
}

__attribute__((noinline, section(".recomp_patch")))
void func_80071148(f32 x, f32 y, f32 z, f32 sine_value, f32 cosine_value, s32 player) {
    func_80075278(matrix_at(matrix_index), hundredth(x), hundredth(y), hundredth(z));
    add_matrix(PUSH_LOAD_MATRIX);
    draw_command(MULTIPLY_MATRIX, rsp_address(WORLD_SCALE_MATRIX));
    set_heading_matrix((FixedMatrix *)matrix_at(matrix_index), sine_value, cosine_value);
    add_matrix(MULTIPLY_MATRIX);
    func_800716B8(frame_buffer, (u8)player);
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
void func_80072EF8(const FixedMatrix *turn, const FixedMatrix *pose, FixedMatrix *target) {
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
