#ifndef LAMBO_GUEST_PIT_STATE_H
#define LAMBO_GUEST_PIT_STATE_H

#include "types.h"

/* The state of a pit stop, shared by the sources that draw it, step it and play
 * its sounds. Every array has one entry for each of the two players, from 0.
 * Evidence: docs/pit-scene-source.md. */

/* Stages, and what the player does in them. guest/pit_stop.c steps them. */
enum PitStage { PIT_ENTER, PIT_WAIT_FOR_FUEL, PIT_FUEL, PIT_TIRES, PIT_EXIT };
#define pit_stage_order ((const s8 *)0x8020fbc0u)       /* stage by step */
#define pit_stage_index S8S(0x8020fbc8u)                /* the step a player is at */
#define pit_restart S8S(0x8020fbccu)                    /* starts all figures over */
#define pit_held U8S(0x8020fbd0u)                       /* the figures stand still */
#define pit_steps_done U8S(0x8020fbd4u)
#define pit_signals U8S(0x8020fbd8u)                    /* enough tire turns; the crew may go on */
#define pit_finished U8S(0x8020fbdcu)

/* Fuel. Pressure counts from 0 to the limit; more spills. */
#define pit_pressure S32S(0x8020fc9cu)
#define pit_pressure_limit S32S(0x80229ca8u)
#define pit_spill_ticks S16S(0x80229cb0u)
#define pit_fuel S32S(0x8020fca4u)                      /* 64 to a pixel of the gauge */

/* Tires, by wheel: front far, front near, rear far, rear near. */
#define pit_directions ((const s32 *)0x8020fb90u)       /* the four stick directions, in order */
#define pit_turns S32S(0x8020fba0u)
#define pit_previous_turns S32S(0x8020fba8u)
#define pit_direction_index S32S(0x8020fbb0u)
#define pit_turn_start U32S(0x80229c78u)                /* game_tick */
#define pit_tires_fitted ((u8 (*)[4])0x8020fb38u)
#define pit_tire_bars ((s8 (*)[4])0x8020fb40u)          /* empty pixels above each bar */
/* Set while both loose wheels of the crew are drawn: the car's own is hidden. */
enum { PIT_WHEEL_FRONT_FAR, PIT_WHEEL_FRONT_NEAR, PIT_WHEEL_REAR_FAR, PIT_WHEEL_REAR_NEAR };
#define pit_wheel_off(wheel, player) U8_AT(0x801126a0u + (u32)(wheel) * 2 + (u32)(player))
#define pit_lift_height F32S(0x80229ca0u)

/* Sound. One engine plays for both players. */
#define pit_mistakes U32S(0x8020fbb8u)                  /* 1 to 6, then 1 again */
#define pit_sound S32_AT(0x80229c80u)
#define pit_engine_ticks U32_AT(0x80229c84u)
#define pit_engine_pitch F32_AT(0x80229c8cu)
#define pit_engine_pitch_sent F32_AT(0x80229c90u)
#define pit_engine_pitch_step F32_AT(0x80229c94u)
#define pit_engine_pitch_after_shift F32_AT(0x80229c98u)

/* The camera path that nothing uses. */
#define pit_camera_key S32S(0x8008c340u)
#define pit_camera_ticks S32S(0x8008c348u)
#define pit_camera_key_count S32S(0x8008c350u)

/* Key frame flags of the figures. */
#define KEY_LOOP_START 0x1
#define KEY_LOOP 0x2                /* back to the loop start, a set number of times */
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

/* A key frame of a figure's script. A loop ends when repeated reaches repeats. */
typedef struct {
    s32 time;
    s32 flags;
    u8 repeats, repeated;
    u8 unknown_0a[2];
    f32 x, y, z;
} Key;
_Static_assert(sizeof(Key) == 0x18, "Key stride");

/* Loops in the scripts of a wheel's crew that wait for the wheel's tire: four
 * for each wheel. */
#define pit_tire_loops ((Key *(*)[16])0x8020fc1cu)

/* A figure or tool that plays a script. */
typedef struct {
    u16 frame, tick;
    u16 loop_start;
    u16 last;
    u16 joints;
    u16 saved_frame;
    f32 x, y, z;
} Actor;
_Static_assert(sizeof(Actor) == 0x18, "Actor stride");

#define JOINT_PUSH 1                /* keeps the parent's matrix */
#define JOINT_POP 2
typedef struct {
    s32 flags;
    f32 x, y, z;
} Joint;
typedef struct {
    f32 degrees, x, y, z;           /* angle over the whole key frame, axis */
} Turn;

/* A figure's data lies in one piece: a mesh address for each joint, the joints,
 * a turn of each joint for each step between two keys, then the keys and the
 * actors of both players. A wheel's crew has two scripts with their actors, for
 * the far and for the near side of the car. These macros work out the parts from
 * the start of the piece. */
enum { FAR_SIDE = 0, NEAR_SIDE = 1 };
#define FIGURE_JOINTS(data, joints) ((data) + (joints) * 4u)
#define FIGURE_TURNS(data, joints) (FIGURE_JOINTS(data, joints) + (joints) * (u32)sizeof(Joint))
#define FIGURE_KEYS(data, joints, keys, side) \
    (FIGURE_TURNS(data, joints) + (joints) * ((keys) - 1u) * (u32)sizeof(Turn) + (side) * 2u * (keys) * (u32)sizeof(Key))
#define FIGURE_ACTORS(data, joints, keys, sides, side) \
    (FIGURE_KEYS(data, joints, keys, sides) + (side) * 2u * (u32)sizeof(Actor))

/* Starts of the data that more than one source uses, with joints and keys. */
#define FUEL_MAN 0x801f90d8u
#define FUEL_MAN_JOINTS 15u
#define FUEL_MAN_KEYS 39u
#define FUEL_HOSE 0x801fbd24u
#define FUEL_HOSE_JOINTS 12u
#define FUEL_HOSE_KEYS 35u
#define FRONT_CREW 0x802039ccu
#define FRONT_CREW_JOINTS 15u
#define FRONT_CREW_KEYS 42u
/* The two loose wheels that a wheel's crew handles have one joint each. */
#define FRONT_WHEEL_1 0x80207188u
#define FRONT_WHEEL_1_KEYS 18u
#define FRONT_WHEEL_2 0x802079ccu
#define FRONT_WHEEL_2_KEYS 14u
#define REAR_WHEEL_1 0x802018b0u
#define REAR_WHEEL_1_KEYS 20u
#define REAR_WHEEL_2 0x802021d4u
#define REAR_WHEEL_2_KEYS 18u
#define LIFT_SCRIPT 0x8020ef18u     /* the keys of the figure that lifts the car */
#define LIFT_KEYS 39u
#define PIT_LIFT_MATRICES 0x80229cb8u

#endif
