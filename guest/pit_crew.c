#include "display_list.h"
#include "native_ticks.h"
#include "pit_state.h"

/* Recovered USA pit crew animation, draw_pit_figure, runtime 0x80070E10..
 * 0x800722F8 (ROM 0x71A10..0x72EF8). It moves one jointed figure or tool to its
 * next frame, plays the sounds of its key frames and draws it. Game thread.
 * Evidence and contracts: docs/race-helpers-source.md. */

typedef struct {
    u32 word[16];
} Matrix;
_Static_assert(sizeof(Matrix) == 0x40, "Matrix stride");

#define STEPS 4
#define game_paused pause_menu

#define key_progress(player) F32_AT(0x801126b0u + (player) * 4)
/* A script that shows or hides a loose wheel leaves its last state here. */
#define wheel_shown U8S(0x801126a8u)
#define WHEELS 4

void stop_sound(s32 id);
/* Turns a pose matrix by the finished key frame. */
void multiply_fixed_matrices(u32 turn, u32 pose, u32 target);
void make_turn_matrices(Matrix *pose, const Turn *turns, s32 joints);    /* back to the first pose */

static void copy_pose(Matrix *to, const Matrix *from, const Actor *actor) {
    for (s32 i = 0; i < actor->joints; ++i) to[i] = from[i];
}

static void play(s32 id) {
    play_sound(id, 0.5f, 0x7fff, CENTER_PAN, 0);
}

static s32 loops_again(Key *key, u32 player) {
    ++key->repeated;
    s32 again = key->repeated < key->repeats;
    if (key->flags & KEY_WAIT_STEPS) again = pit_steps_done[player] < STEPS;
    if (key->flags & KEY_WAIT_SIGNAL) again = pit_signals[player] == 0;
    if (key->flags & KEY_LOOP_ALWAYS) again = 1;
    if (pit_restart[player] != 0) again = 0;
    return again;
}

static void play_key_sounds(s32 flags, u32 player) {
    if (flags & KEY_SOUND_1) play(player == 0 ? 24 : 79);
    if (flags & KEY_SOUND_2) play(player == 0 ? 26 : 81);
    if (flags & KEY_SOUND_3) play(player == 0 ? 27 : 82);
    if (flags & KEY_SOUND_4) play(player == 0 ? 45 : 83);
    if (flags & KEY_SOUND_5) {
        play(player == 0 ? 45 : 83);
        stop_sound(player == 0 ? 46 : 84);
    }
}

/* Starts the next key frame and returns its length. */
static s32 next_key(Matrix *pose, Matrix *saved, Key *keys, const Turn *turns, Actor *actor, u32 player) {
    ++actor->frame;
    if (keys[actor->frame].flags & KEY_SAVE_POSE) {
        copy_pose(saved + actor->joints, pose, actor);
        actor->saved_frame = actor->frame;
    }
    if (keys[actor->frame].flags & KEY_RESTORE_POSE) {
        keys[actor->frame].flags -= KEY_RESTORE_POSE;
        copy_pose(pose, saved + actor->joints, actor);
        actor->frame = actor->saved_frame;
    }
    if (keys[actor->frame].flags & KEY_LOOP_START) {
        copy_pose(saved, pose, actor);
        actor->loop_start = actor->frame;
    }
    if (keys[actor->frame].flags & (KEY_LOOP | KEY_LOOP_ALWAYS)) {
        if (loops_again(&keys[actor->frame], player)) {
            copy_pose(pose, saved, actor);
            actor->frame = actor->loop_start;
        } else {
            keys[actor->frame].repeated = 0;
        }
    }
    if (keys[actor->frame].flags & KEY_STEP_DONE) ++pit_steps_done[player];
    if (keys[actor->frame].flags & KEY_SIGNAL) ++pit_signals[player];
    if (actor->frame >= actor->last) {
        make_turn_matrices(pose, turns, actor->joints);
        actor->frame = 1;
    } else {
        if (keys[actor->frame].flags & KEY_FINISHED) pit_finished[player] = 1;
        play_key_sounds(keys[actor->frame].flags, player);
    }
    actor->tick = 1;
    return keys[actor->frame + 1].time - keys[actor->frame].time;
}

static void note_shown(const Key *keys, const Actor *actor, u32 player) {
    #define SCRIPT(data, count, side) FIGURE_KEYS(data, 1, count, side) + player * (count) * sizeof(Key)
    /* The first and then the second loose wheel, in the order of pit_wheel_off. */
    const u32 scripts[WHEELS * 2] = {
        SCRIPT(FRONT_WHEEL_1, FRONT_WHEEL_1_KEYS, FAR_SIDE), SCRIPT(FRONT_WHEEL_1, FRONT_WHEEL_1_KEYS, NEAR_SIDE),
        SCRIPT(REAR_WHEEL_1, REAR_WHEEL_1_KEYS, FAR_SIDE), SCRIPT(REAR_WHEEL_1, REAR_WHEEL_1_KEYS, NEAR_SIDE),
        SCRIPT(FRONT_WHEEL_2, FRONT_WHEEL_2_KEYS, FAR_SIDE), SCRIPT(FRONT_WHEEL_2, FRONT_WHEEL_2_KEYS, NEAR_SIDE),
        SCRIPT(REAR_WHEEL_2, REAR_WHEEL_2_KEYS, FAR_SIDE), SCRIPT(REAR_WHEEL_2, REAR_WHEEL_2_KEYS, NEAR_SIDE),
    };
    #undef SCRIPT
    for (u32 i = 0; i < WHEELS * 2; ++i)
        if (scripts[i] == (u32)keys) wheel_shown[i] = (keys[actor->frame].flags & KEY_HIDE) == 0;
    for (u32 i = 0; i < WHEELS; ++i)
        pit_wheel_off(i, player) = wheel_shown[WHEELS + i] != 0 && wheel_shown[i] != 0;
}

/* A hidden key frame still shows its first tick after a visible one. */
static s32 joint_hidden(const Key *keys, const Actor *actor, s32 joint) {
    const Key *const key = &keys[actor->frame];
    if (!(key->flags & KEY_HIDE) && !((key->flags & KEY_HIDE_PARTS) && joint != 0)) return 0;
    return actor->frame == 0 || (key[-1].flags & KEY_HIDE) || actor->tick >= 2;
}

__attribute__((section(".recomp_patch")))
void draw_pit_figure(Matrix *matrices, Matrix *pose, Matrix *saved, const Joint *joints, Key *keys,
                   const u32 *meshes, const Turn *turns, Actor *actor, s32 player_argument) {
    const u32 player = (u8)player_argument;
    s32 length = keys[actor->frame + 1].time - keys[actor->frame].time;
    if (is_last_tick()) {
        if (keys[actor->frame].flags & KEY_ABORT) pit_restart[player] = 1;
        if (pit_restart[player] != 0) {
            /* The step below then reaches the last key frame and starts over. */
            actor->frame = (u16)(actor->last - 1);
            actor->tick = (u16)length;
            pit_steps_done[player] = 0;
            pit_signals[player] = 0;
            pit_finished[player] = 0;
        }
        ++actor->tick;
        if ((game_paused != 0 || pit_held[player] != 0) && actor->tick != length + 1) --actor->tick;
        if (length < actor->tick) length = next_key(pose, saved, keys, turns, actor, player);
    }

    turns += actor->frame * actor->joints;
    const Key *const key = &keys[actor->frame];
    const f32 progress = (f32)actor->tick / (f32)length;
    key_progress(player) = progress;
    const f32 x = (key[1].x - key->x) * progress + (actor->x + key->x);
    const f32 y = (key[1].y - key->y) * progress + (actor->y + key->y);
    const f32 z = (key[1].z - key->z) * progress + (actor->z + key->z);
    if (LIFT_SCRIPT + player * LIFT_KEYS * sizeof(Key) == (u32)keys) pit_lift_height[player] = y;
    clear_geometry(0x3000u);
    set_geometry(0x2000u);
    note_shown(keys, actor, player);

    /* Each joint has a place, a turn within the key frame and a pose. */
    for (s32 i = 0; i < actor->joints; ++i, matrices += 3) {
        const Joint *const joint = &joints[i];
        const Turn *const turn = &turns[i];
        if (joint->flags & JOINT_POP) draw_command(POP_MATRIX, 0);
        matrices[2] = pose[i];
        const f32 degrees = turn->degrees * progress;
        if (i == 0) make_move_matrix((u32)&matrices[0], joint->x + x, joint->y + y, joint->z + z);
        else make_move_matrix((u32)&matrices[0], joint->x, joint->y, joint->z);
        make_turn_matrix((u32)&matrices[1], degrees, turn->x, turn->y, turn->z);
        draw_command(joint->flags & JOINT_PUSH ? PUSH_MATRIX : MULTIPLY_MATRIX, rsp_address(&matrices[0]));
        draw_command(MULTIPLY_MATRIX, rsp_address(&matrices[1]));
        draw_command(MULTIPLY_MATRIX, rsp_address(&matrices[2]));
        if (actor->tick == length && pit_held[player] == 0)
            multiply_fixed_matrices((u32)&matrices[1], (u32)&pose[i], (u32)&pose[i]);
        if (!joint_hidden(keys, actor, i)) draw_command(RUN_LIST, meshes[i]);
    }
}
