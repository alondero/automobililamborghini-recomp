#ifndef LAMBO_GUEST_RACE_RECORDS_H
#define LAMBO_GUEST_RACE_RECORDS_H

#include "types.h"

/* The race records every subsystem shares. A field named unknown_XX has a
 * known offset only: docs/guest-naming.md. Layouts and
 * evidence: docs/race-core-source.md. */
#define WHEELS 4
#define FIRST_COMPUTER_CHANNEL 5    /* channels 1 to 4 are human */

/* Vehicle (scene object) record, stride 0x10C. */
typedef struct {
    u16 flags;
    u16 first_part;         /* first of four linked wheel parts */
    s16 next_object, previous_object;   /* object list; free records use previous */
    u32 model;              /* display list, detail model or track segments */
    s16 matrix_block;       /* index, for reflection objects */
    s16 channel;            /* 1..4 human, 5 and above computer cars */
    s16 turns;              /* which of the turns below apply: 8, 0x10, 0x20 */
    u16 category;           /* engine table row, docs/CAR_DIFFERENCES.md; the track
                             * segment of a trigger or scenery object */
    f32 position_x, position_y, position_z;
    /* Ground normal. The x component is stored with its sign turned. */
    f32 ground_normal_neg_x, ground_normal_y, ground_normal_z;
    f32 tilt_x, tilt_y, tilt_z;     /* unit axis of the ground-normal turn */
    f32 pitch_sin, pitch_cos;
    f32 facing_x, facing_z; /* unit facing pair */
    f32 roll_sin, roll_cos;
    s16 rotation_y, rotation_x, rotation_z; /* degrees times 64 */
    s16 matrix;             /* in the frame being built; -1 when not drawn */
    s16 parent_object;
    s16 linked_object;      /* car -> reflection -> shadow object chain */
    f32 tilt_sin, tilt_cos; /* a cosine of 1 skips the turn */
    f32 yaw_sin, yaw_cos;   /* yaw step applied by the next update */
    f32 velocity_x, velocity_y, velocity_z;
    f32 velocity_change_x, velocity_change_y, velocity_change_z;  /* scaled; old less new velocity */
    s16 contact;            /* wheels on the ground, bits 0..3; last update's plane, bits 4..7 */
    s16 wheel_surface[WHEELS];
    u8 unknown_8e[2];
    s32 speed;              /* checkpoint objects keep their event id here */
    f32 wheel_force;        /* engine force passed to the physics body */
    f32 driven_rate;        /* mean of the two rear wheel rates */
    s16 torque;
    s16 engine_speed;
    f32 brake_demand;
    u8 unknown_a4[4];
    s16 gear;               /* 0 is neutral */
    s16 throttle_demand;    /* percent */
    s16 brake_latch;
    s16 clutch;             /* nonzero disconnects the engine */
    s16 manual_gearbox;
    s16 steering_demand;    /* degrees */
    s16 steering_accumulator;
    s16 light;              /* tunnel flag, plus 2 with three or four players */
    s16 light_slot;
    u8 unknown_ba[2];
    f32 light_scale;
    s16 texture_u, texture_v;   /* reflection scroll, 0..255 */
    s16 texture_width, texture_height;
    s16 wheel_rate[WHEELS];
    f32 tire_grip[WHEELS];
    s16 unknown_e0;         /* only ever cleared */
    u8 unknown_e2[2];
    f32 fall_speed;         /* vertical velocity, 0 with three or more wheels down */
    s16 suspension_travel[WHEELS];
    s16 wheel_load[WHEELS];
    f32 suspension_rate[WHEELS];
    u8 unknown_108[4];
} Vehicle;
_Static_assert(sizeof(Vehicle) == 0x10c, "Vehicle stride");
_Static_assert(__builtin_offsetof(Vehicle, matrix_block) == 0x0c, "matrix_block");
_Static_assert(__builtin_offsetof(Vehicle, position_x) == 0x14, "position");
_Static_assert(__builtin_offsetof(Vehicle, facing_x) == 0x40, "facing");
_Static_assert(__builtin_offsetof(Vehicle, linked_object) == 0x5a, "linked object");
_Static_assert(__builtin_offsetof(Vehicle, rotation_y) == 0x50, "rotation");
_Static_assert(__builtin_offsetof(Vehicle, yaw_sin) == 0x64, "yaw");
_Static_assert(__builtin_offsetof(Vehicle, contact) == 0x84, "contact");
_Static_assert(__builtin_offsetof(Vehicle, light) == 0xb6, "light");
_Static_assert(__builtin_offsetof(Vehicle, channel) == 0x0e, "channel");
_Static_assert(__builtin_offsetof(Vehicle, category) == 0x12, "category");
_Static_assert(__builtin_offsetof(Vehicle, matrix) == 0x56, "matrix");
_Static_assert(__builtin_offsetof(Vehicle, velocity_change_x) == 0x78, "velocity change");
_Static_assert(__builtin_offsetof(Vehicle, throttle_demand) == 0xaa, "throttle demand");
_Static_assert(__builtin_offsetof(Vehicle, brake_latch) == 0xac, "brake latch");
_Static_assert(__builtin_offsetof(Vehicle, steering_demand) == 0xb2, "steering demand");
_Static_assert(__builtin_offsetof(Vehicle, steering_accumulator) == 0xb4, "steering accumulator");
_Static_assert(__builtin_offsetof(Vehicle, texture_u) == 0xc0, "texture scroll");
_Static_assert(__builtin_offsetof(Vehicle, fall_speed) == 0xe4, "fall speed");
_Static_assert(__builtin_offsetof(Vehicle, suspension_rate) == 0xf8, "suspension rate");
_Static_assert(__builtin_offsetof(Vehicle, velocity_x) == 0x6c, "velocity");
_Static_assert(__builtin_offsetof(Vehicle, wheel_surface) == 0x86, "wheel surface");
_Static_assert(__builtin_offsetof(Vehicle, speed) == 0x90, "speed");
_Static_assert(__builtin_offsetof(Vehicle, brake_demand) == 0xa0, "brake demand");
_Static_assert(__builtin_offsetof(Vehicle, gear) == 0xa8, "gear");
_Static_assert(__builtin_offsetof(Vehicle, clutch) == 0xae, "clutch");
_Static_assert(__builtin_offsetof(Vehicle, light_scale) == 0xbc, "light scale");
_Static_assert(__builtin_offsetof(Vehicle, wheel_rate) == 0xc8, "wheel rate");
_Static_assert(__builtin_offsetof(Vehicle, tire_grip) == 0xd0, "tire grip");
_Static_assert(__builtin_offsetof(Vehicle, suspension_travel) == 0xe8, "suspension");

/* Racer record, stride 0x84, indexed by channel (1-based). */
#define RACER_RUNNING 0
#define RACER_FINISHED 1
#define RACER_TIMED_OUT 2
#define RACER_ENTERING_PIT 3
typedef struct {
    s16 active;
    s16 status;
    s16 rank;               /* live rank */
    s16 place;              /* rank frozen when the racer finished */
    s16 lap;
    s16 checkpoint_lap;     /* laps counted by the checkpoint path */
    s16 route;              /* row of the route table */
    s16 waypoint;
    s16 next_waypoint;
    u8 unknown_12[2];
    f32 along, across;      /* offset from the waypoint, world units / 100 */
    f32 lap_percent;
    f32 progress;           /* lap_percent plus 100 for each checkpoint lap */
    s16 sector;             /* track sector under the car */
    s16 last_sector;
    s16 in_tunnel;          /* selects the engine sound's echo level */
    u8 unknown_2a[2];
    s16 chosen_lane;        /* computer cars: the lane last chosen; never read */
    s16 mistake_delay;      /* until the next mistake; in the pits, updates left of the stop */
    s16 mistake_ticks;      /* updates left of the current mistake */
    s16 wander_ticks;       /* updates since wander_step changed */
    s16 wander_step;        /* index of lane_wander */
    s16 grid_rank;          /* rank at the start line */
    f32 pace, pace_target, pace_step;   /* percent; the catch-up control */
    s16 pace_whole;         /* follows pace by one percent an update */
    u8 unknown_46[2];
    f32 pace_grip;          /* added to tire grip */
    f32 pace_ratio;         /* scales the overall gear ratio */
    s16 pit_view;           /* nonzero selects the pit view */
    s16 pit_wanted;         /* a computer car needs tires or fuel */
    s16 tire_warning_delay;
    s16 fuel_warning_delay;
    f32 fuel;               /* percent */
    s16 sputter_delay;
    s16 sputter_phase;      /* odd phases fire, even phases cut out */
    f32 engine_pitch;       /* computer cars; read by the audio update */
    s16 spin_surface[2];    /* rear tires; -1 when the tire does not spin */
    f32 spin_amount[2];
    s16 slide_surface[WHEELS];  /* -1 when the tire does not slide */
    s16 tire_sound;         /* playing now, or -1 */
    s16 tire_echo;
    s16 tire_sound_delay;   /* updates until another sound can start */
    s16 impact_delay;       /* updates until the next wall impact sound */
    s16 pass_sound_delay;   /* until a passing car may sound again */
    s16 wrong_way_delay;
} Racer;
_Static_assert(sizeof(Racer) == 0x84, "Racer stride");
_Static_assert(__builtin_offsetof(Racer, place) == 0x06, "place");
_Static_assert(__builtin_offsetof(Racer, pit_view) == 0x50, "pit view");
_Static_assert(__builtin_offsetof(Racer, tire_warning_delay) == 0x54, "tire warning");
_Static_assert(__builtin_offsetof(Racer, spin_surface) == 0x64, "spin surface");
_Static_assert(__builtin_offsetof(Racer, route) == 0x0c, "route");
_Static_assert(__builtin_offsetof(Racer, lap_percent) == 0x1c, "lap percent");
_Static_assert(__builtin_offsetof(Racer, sector) == 0x24, "sector");
_Static_assert(__builtin_offsetof(Racer, mistake_delay) == 0x2e, "mistake_delay");
_Static_assert(__builtin_offsetof(Racer, grid_rank) == 0x36, "grid rank");
_Static_assert(__builtin_offsetof(Racer, pace_whole) == 0x44, "whole pace");
_Static_assert(__builtin_offsetof(Racer, pace_grip) == 0x48, "pace grip");
_Static_assert(__builtin_offsetof(Racer, fuel) == 0x58, "fuel");
_Static_assert(__builtin_offsetof(Racer, engine_pitch) == 0x60, "engine pitch");
_Static_assert(__builtin_offsetof(Racer, slide_surface) == 0x70, "slide surface");
_Static_assert(__builtin_offsetof(Racer, tire_sound) == 0x78, "tire sound");
_Static_assert(__builtin_offsetof(Racer, impact_delay) == 0x7e, "impact delay");

/* Model part, stride 0x40, linked through next_part. A car's are its wheels. */
typedef struct {
    s16 object;
    s16 next_part;
    s16 list_next, list_previous;   /* part list; free records use previous */
    u32 mesh;
    s16 flags;              /* 0x40 hides the part */
    s16 unknown_0e, unknown_10, unknown_12;    /* copied, never read */
    s16 tilt_angle;         /* degrees about the x axis */
    s16 steer_angle;
    s16 roll_angle;
    s16 offset_x;
    s16 height;
    s16 offset_z;
    u8 color[4];            /* red, green, blue, opacity */
    u8 unknown_24[0x1c];
} Part;
_Static_assert(sizeof(Part) == 0x40, "Part stride");
_Static_assert(__builtin_offsetof(Part, steer_angle) == 0x16, "steer angle");
_Static_assert(__builtin_offsetof(Part, height) == 0x1c, "height");
_Static_assert(__builtin_offsetof(Part, color) == 0x20, "color");

/* One part of a model in ROM; the spawner copies it into a Part. */
typedef struct {
    s16 more;               /* -1 on the last part */
    s16 flags;
    u32 mesh;
    s16 unknown_08, unknown_0a, unknown_0c;    /* for unknown_0e to 12 of Part */
    s16 tilt_angle;
    s16 steer_angle;
    s16 roll_angle;
    s16 offset_x;
    s16 height;
    s16 offset_z;
    u8 color[4];
    u8 unknown_1e[2];
} ModelPart;
_Static_assert(sizeof(ModelPart) == 0x20, "ModelPart stride");
_Static_assert(__builtin_offsetof(ModelPart, steer_angle) == 0x10, "model steer angle");
_Static_assert(__builtin_offsetof(ModelPart, color) == 0x1a, "model color");

/* One of a matrix block's rows, docs/race-helpers-source.md. */
typedef struct {
    s32 word[4];
} MatrixRow;

/* One controller's last reading. A failed controller keeps its older values. */
typedef struct {
    u16 buttons;
    s8 stick_x, stick_y;
    u8 error;
    u8 unused;
} Pad;
_Static_assert(sizeof(Pad) == 6, "Pad stride");

/* Engine table row, stride 0x34, one per vehicle category. */
typedef struct {
    s16 idle_speed;
    s16 shift_speed;
    s16 top_speed;
    u8 unknown_06[2];
    s16 top_gear;
    u8 unknown_0a[2];
    f32 final_ratio;
    f32 gear_ratio[7];
    f32 fuel_rate;
    s32 torque_curve;       /* guest address: one s16 for each 64 rev/min */
} Engine;
_Static_assert(sizeof(Engine) == 0x34, "Engine stride");
_Static_assert(__builtin_offsetof(Engine, fuel_rate) == 0x2c, "fuel rate");

#endif
