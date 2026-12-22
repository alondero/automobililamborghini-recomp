#include "display_list.h"

/* Recovered USA pit crew animation, func_80071A10, runtime 0x80070E10..
 * 0x800722F8 (ROM 0x71A10..0x72EF8). It moves one jointed figure or tool to its
 * next frame, plays the sounds of its key frames and draws it. Game thread.
 * Evidence and contracts: docs/race-helpers-source.md. */

/* Key frame flags. */
#define KEY_LOOP 0x2                /* back to the loop start, a set number of times */
#define KEY_LOOP_START 0x1
#define KEY_ABORT 0x4
#define KEY_HIDE 0x8
#define KEY_STEP_DONE 0x10          /* counts for KEY_WAIT_STEPS */
#define KEY_WAIT_STEPS 0x20         /* repeats until four steps are done */
#define KEY_SIGNAL 0x40             /* ends KEY_WAIT_SIGNAL */
#define KEY_WAIT_SIGNAL 0x80
#define KEY_HIDE_PARTS 0x100        /* all but the first joint */
#define KEY_SAVE_POSE 0x200
#define KEY_RESTORE_POSE 0x400      /* once */
#define KEY_LOOP_ALWAYS 0x800
#define KEY_SOUND_1 0x1000
#define KEY_SOUND_2 0x2000
#define KEY_SOUND_3 0x4000
#define KEY_SOUND_4 0x8000
#define KEY_SOUND_5 0x10000         /* sound 4, and ends one more */
#define KEY_FINISHED 0x20000

typedef struct {
    s32 time;
    s32 flags;
    u8 repeats, repeated;
    u8 unknown_0a[2];
    f32 x, y, z;
} Key;
_Static_assert(sizeof(Key) == 0x18, "Key stride");

#define JOINT_PUSH 1                /* keeps the parent's matrix */
#define JOINT_POP 2
typedef struct {
    s32 flags;
    f32 x, y, z;
} Joint;

typedef struct {
    f32 degrees, x, y, z;           /* angle over the whole key frame, axis */
} Turn;

typedef struct {
    u16 frame, tick;
    u16 loop_start;
    u16 last;
    u16 joints;
    u16 saved_frame;
    f32 x, y, z;
} Actor;

typedef struct {
    u32 word[16];
} Matrix;
_Static_assert(sizeof(Matrix) == 0x40, "Matrix stride");

/* One byte for each of the two players. */
#define pit_flag(address, player) U8_AT((address) + (player))
#define pit_aborted(player) pit_flag(0x8020fbccu, player)
#define pit_held(player) pit_flag(0x8020fbd0u, player)
#define pit_steps(player) pit_flag(0x8020fbd4u, player)
#define pit_signals(player) pit_flag(0x8020fbd8u, player)
#define pit_finished(player) pit_flag(0x8020fbdcu, player)
#define STEPS 4
#define game_paused S16_AT(0x800ce808u)

#define key_progress(player) F32_AT(0x801126b0u + (player) * 4)
/* Height of the actor that plays the first script. */
#define lift_height(player) F32_AT(0x80229ca0u + (player) * 4)
#define LIFT_SCRIPT(player) (0x8020ef18u + (player) * 936)

/* Eight scripts show or hide one thing each; a pair of them shares a flag. */
#define actor_shown(index) U8_AT(0x801126a8u + (index))
#define pair_shown(pair, player) U8_AT(0x801126a0u + (pair) * 2 + (player))
#define PAIRS 4

void func_80066F84(s32 id, f32 pitch, s32 volume, s32 pan, s32 echo);
void func_800673A0(s32 id);
/* Turns a pose matrix by the finished key frame. */
void func_80072EF8(u32 turn, u32 pose, u32 target);
void func_80073A34(Matrix *pose, const Turn *turns, s32 joints);    /* back to the first pose */

static void copy_pose(Matrix *to, const Matrix *from, const Actor *actor) {
    for (s32 i = 0; i < actor->joints; ++i) to[i] = from[i];
}

static void play(s32 id) {
    func_80066F84(id, 0.5f, 0x7fff, 64, 0);
}

static s32 loops_again(Key *key, u32 player) {
    ++key->repeated;
    s32 again = key->repeated < key->repeats;
    if (key->flags & KEY_WAIT_STEPS) again = pit_steps(player) < STEPS;
    if (key->flags & KEY_WAIT_SIGNAL) again = pit_signals(player) == 0;
    if (key->flags & KEY_LOOP_ALWAYS) again = 1;
    if (pit_aborted(player) != 0) again = 0;
    return again;
}

static void play_key_sounds(s32 flags, u32 player) {
    if (flags & KEY_SOUND_1) play(player == 0 ? 24 : 79);
    if (flags & KEY_SOUND_2) play(player == 0 ? 26 : 81);
    if (flags & KEY_SOUND_3) play(player == 0 ? 27 : 82);
    if (flags & KEY_SOUND_4) play(player == 0 ? 45 : 83);
    if (flags & KEY_SOUND_5) {
        play(player == 0 ? 45 : 83);
        func_800673A0(player == 0 ? 46 : 84);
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
    if (keys[actor->frame].flags & KEY_STEP_DONE) ++pit_steps(player);
    if (keys[actor->frame].flags & KEY_SIGNAL) ++pit_signals(player);
    if (actor->frame >= actor->last) {
        func_80073A34(pose, turns, actor->joints);
        actor->frame = 1;
    } else {
        if (keys[actor->frame].flags & KEY_FINISHED) pit_finished(player) = 1;
        play_key_sounds(keys[actor->frame].flags, player);
    }
    actor->tick = 1;
    return keys[actor->frame + 1].time - keys[actor->frame].time;
}

static void note_shown(const Key *keys, const Actor *actor, u32 player) {
    const u32 scripts[PAIRS * 2] = {
        0x802072acu + player * 432, 0x8020760cu + player * 432,
        0x802019f4u + player * 480, 0x80201db4u + player * 480,
        0x80207ab0u + player * 336, 0x80207d50u + player * 336,
        0x802022f8u + player * 432, 0x80202658u + player * 432,
    };
    for (u32 i = 0; i < PAIRS * 2; ++i)
        if (scripts[i] == (u32)keys) actor_shown(i) = (keys[actor->frame].flags & KEY_HIDE) == 0;
    for (u32 i = 0; i < PAIRS; ++i)
        pair_shown(i, player) = actor_shown(PAIRS + i) != 0 && actor_shown(i) != 0;
}

/* A hidden key frame still shows its first tick after a visible one. */
static s32 joint_hidden(const Key *keys, const Actor *actor, s32 joint) {
    const Key *const key = &keys[actor->frame];
    if (!(key->flags & KEY_HIDE) && !((key->flags & KEY_HIDE_PARTS) && joint != 0)) return 0;
    return actor->frame == 0 || (key[-1].flags & KEY_HIDE) || actor->tick >= 2;
}

__attribute__((section(".recomp_patch")))
void func_80071A10(Matrix *matrices, Matrix *pose, Matrix *saved, const Joint *joints, Key *keys,
                   const u32 *meshes, const Turn *turns, Actor *actor, s32 player_argument) {
    const u32 player = (u8)player_argument;
    s32 length = keys[actor->frame + 1].time - keys[actor->frame].time;
    if (keys[actor->frame].flags & KEY_ABORT) pit_aborted(player) = 1;
    if (pit_aborted(player) != 0) {
        /* The step below then reaches the last key frame and starts over. */
        actor->frame = (u16)(actor->last - 1);
        actor->tick = (u16)length;
        pit_steps(player) = 0;
        pit_signals(player) = 0;
        pit_finished(player) = 0;
    }
    ++actor->tick;
    if ((game_paused != 0 || pit_held(player) != 0) && actor->tick != length + 1) --actor->tick;
    if (length < actor->tick) length = next_key(pose, saved, keys, turns, actor, player);

    turns += actor->frame * actor->joints;
    const Key *const key = &keys[actor->frame];
    const f32 progress = (f32)actor->tick / (f32)length;
    key_progress(player) = progress;
    const f32 x = (key[1].x - key->x) * progress + (actor->x + key->x);
    const f32 y = (key[1].y - key->y) * progress + (actor->y + key->y);
    const f32 z = (key[1].z - key->z) * progress + (actor->z + key->z);
    if (LIFT_SCRIPT(player) == (u32)keys) lift_height(player) = y;
    clear_geometry(0x3000u);
    set_geometry(0x2000u);
    note_shown(keys, actor, player);

    /* Each joint has a place, a turn within the key frame and a pose. */
    for (s32 i = 0; i < actor->joints; ++i, matrices += 3) {
        const Joint *const joint = &joints[i];
        const Turn *const turn = &turns[i];
        if (joint->flags & JOINT_POP) draw_command(0xbd000000u, 0);
        matrices[2] = pose[i];
        const f32 degrees = turn->degrees * progress;
        if (i == 0) func_80075278((u32)&matrices[0], joint->x + x, joint->y + y, joint->z + z);
        else func_80075278((u32)&matrices[0], joint->x, joint->y, joint->z);
        func_80076024((u32)&matrices[1], degrees, turn->x, turn->y, turn->z);
        draw_command(joint->flags & JOINT_PUSH ? PUSH_MATRIX : MULTIPLY_MATRIX, rsp_address(&matrices[0]));
        draw_command(MULTIPLY_MATRIX, rsp_address(&matrices[1]));
        draw_command(MULTIPLY_MATRIX, rsp_address(&matrices[2]));
        if (actor->tick == length && pit_held(player) == 0)
            func_80072EF8((u32)&matrices[1], (u32)&pose[i], (u32)&pose[i]);
        if (!joint_hidden(keys, actor, i)) draw_command(0x06000000u, meshes[i]);
    }
}
