#ifndef LAMBO_GUEST_RACE_WORLD_H
#define LAMBO_GUEST_RACE_WORLD_H

#include "race_seam.h"

/* USA guest bindings shared by the race-core bodies: race setup, race
 * cameras, engine, wall collision and track triggers. All accesses compile
 * for the big-endian MIPS guest and are never cast over host RDRAM. A field
 * named field_XX or a value named D_XXXXXXXX has a recovered width and
 * address only. Layouts and evidence: docs/race-core-source.md. */
typedef signed char s8;
typedef unsigned char u8;
typedef signed short s16;
typedef unsigned short u16;
typedef signed int s32;
typedef unsigned int u32;
typedef float f32;
typedef double f64;

#define U8_AT(address) (*(u8 *)(u32)(address))
#define S16_AT(address) (*(s16 *)(u32)(address))
#define U16_AT(address) (*(u16 *)(u32)(address))
#define S32_AT(address) (*(s32 *)(u32)(address))
#define U32_AT(address) (*(u32 *)(u32)(address))
#define F32_AT(address) (*(f32 *)(u32)(address))
#define F64_AT(address) (*(f64 *)(u32)(address))
#define S16S(address) ((s16 *)(u32)(address))
#define F32S(address) ((f32 *)(u32)(address))

#define WHEELS 4
#define FIRST_COMPUTER_CHANNEL 5

/* Vehicle (scene object) record, stride 0x10C. */
typedef struct {
    u16 flags;
    u16 first_part;         /* first of four linked wheel parts */
    s16 next_object, previous_object;   /* object list; free records use previous */
    u32 texture;
    s16 field_0c;           /* matrix block of a reflection object */
    s16 channel;            /* 1..4 human, 5 and above computer cars */
    s16 field_10;
    u16 category;           /* engine table row, docs/CAR_DIFFERENCES.md */
    f32 position_x, position_y, position_z;
    f32 field_20, field_24, field_28;   /* ground normal is (-20, 24, 28) */
    f32 tilt_x, tilt_y, tilt_z;     /* unit axis of the ground-normal turn */
    f32 pitch_sin, pitch_cos;
    f32 facing_x, facing_z; /* unit facing pair */
    f32 roll_sin, roll_cos;
    s16 rotation_y, rotation_x, rotation_z; /* degrees times 64 */
    u8 unknown_56[2];
    s16 parent_object;
    s16 linked_object;      /* car -> reflection -> shadow object chain */
    f32 tilt_sin, tilt_cos; /* a cosine of 1 skips the turn */
    f32 yaw_sin, yaw_cos;   /* yaw step applied by the next update */
    f32 velocity_x, velocity_y, velocity_z;
    u8 unknown_78[0x0c];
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
    u8 unknown_b4[2];
    s16 field_b6;           /* tunnel flag, plus 2 with three or four players */
    u8 unknown_b8[4];
    f32 field_bc;
    s16 texture_u, texture_v;   /* reflection scroll, 0..255 */
    u8 unknown_c4[4];
    s16 wheel_rate[WHEELS];
    f32 tire_grip[WHEELS];
    s16 field_e0;
    u8 unknown_e2[2];
    f32 fall_speed;         /* vertical velocity, 0 with three or more wheels down */
    s16 suspension_travel[WHEELS];
    s16 field_f0[WHEELS];
    f32 suspension_push[WHEELS];
    u8 unknown_108[4];
} Vehicle;
_Static_assert(sizeof(Vehicle) == 0x10c, "Vehicle stride");
_Static_assert(__builtin_offsetof(Vehicle, field_0c) == 0x0c, "field_0c");
_Static_assert(__builtin_offsetof(Vehicle, position_x) == 0x14, "position");
_Static_assert(__builtin_offsetof(Vehicle, facing_x) == 0x40, "facing");
_Static_assert(__builtin_offsetof(Vehicle, linked_object) == 0x5a, "linked object");
_Static_assert(__builtin_offsetof(Vehicle, rotation_y) == 0x50, "rotation");
_Static_assert(__builtin_offsetof(Vehicle, yaw_sin) == 0x64, "yaw");
_Static_assert(__builtin_offsetof(Vehicle, contact) == 0x84, "contact");
_Static_assert(__builtin_offsetof(Vehicle, field_b6) == 0xb6, "field_b6");
_Static_assert(__builtin_offsetof(Vehicle, fall_speed) == 0xe4, "fall speed");
_Static_assert(__builtin_offsetof(Vehicle, suspension_push) == 0xf8, "suspension push");
_Static_assert(__builtin_offsetof(Vehicle, velocity_x) == 0x6c, "velocity");
_Static_assert(__builtin_offsetof(Vehicle, wheel_surface) == 0x86, "wheel surface");
_Static_assert(__builtin_offsetof(Vehicle, speed) == 0x90, "speed");
_Static_assert(__builtin_offsetof(Vehicle, brake_demand) == 0xa0, "brake demand");
_Static_assert(__builtin_offsetof(Vehicle, gear) == 0xa8, "gear");
_Static_assert(__builtin_offsetof(Vehicle, clutch) == 0xae, "clutch");
_Static_assert(__builtin_offsetof(Vehicle, field_bc) == 0xbc, "field_bc");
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
    u8 unknown_2a[4];
    s16 field_2e;
    s16 field_30;
    s16 field_32;
    s16 field_34;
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
    s16 field_80;
    s16 wrong_way_delay;
} Racer;
_Static_assert(sizeof(Racer) == 0x84, "Racer stride");
_Static_assert(__builtin_offsetof(Racer, route) == 0x0c, "route");
_Static_assert(__builtin_offsetof(Racer, lap_percent) == 0x1c, "lap percent");
_Static_assert(__builtin_offsetof(Racer, sector) == 0x24, "sector");
_Static_assert(__builtin_offsetof(Racer, field_2e) == 0x2e, "field_2e");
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
    s16 field_0c;
    s16 field_0e, field_10, field_12;
    s16 field_14;
    s16 steer_angle;
    s16 roll_angle;
    s16 field_1a;
    s16 height;
    s16 field_1e;
    u8 field_20[4];
    u8 unknown_24[0x1c];
} Part;
_Static_assert(sizeof(Part) == 0x40, "Part stride");
_Static_assert(__builtin_offsetof(Part, steer_angle) == 0x16, "steer angle");
_Static_assert(__builtin_offsetof(Part, height) == 0x1c, "height");
_Static_assert(__builtin_offsetof(Part, field_20) == 0x20, "field_20");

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

/* Race tables in the port's expanded race-field storage
 * (docs/race-fields.md): vehicles 0x800B69A8 -> 0x80910000, racers
 * 0x800A5EE8 -> 0x80902000, parts 0x800B8910 -> 0x80918000 and the
 * channel-to-vehicle map 0x800CE818 -> 0x80901100. */
#define vehicles ((Vehicle *)0x80910000u)
#define racers ((Racer *)0x80902000u)
#define parts ((Part *)0x80918000u)
#define vehicle_of_channel S16S(0x80901100u)
#define engines ((Engine *)0x8013e0f0u)

/* Track data. A waypoint is x, z, width; a route is a run of waypoints with
 * links to the previous and next route and to the pit lane. */
typedef struct {
    f32 x, z;
    s16 width;
    s16 event;              /* docs/track-triggers-source.md */
    u8 unknown_0c[4];
} Waypoint;
_Static_assert(sizeof(Waypoint) == 0x10, "Waypoint stride");
#define waypoints ((Waypoint *)U32_AT(0x800bf1c8u))
typedef struct {
    s16 x, y, z;
    u8 unknown_06[6];
    u8 color[3];            /* also lights the cars, docs/race-helpers-source.md */
    u8 unknown_0f;
} TrackVertex;
_Static_assert(sizeof(TrackVertex) == 0x10, "TrackVertex stride");
#define track_vertices ((TrackVertex *)U32_AT(0x800bf1c0u))
/* One triangle of the collision surface. */
typedef struct {
    u16 vertex[3];
    s16 neighbor[3];        /* across edges 0-1, 1-2 and 2-0; negative at a wall */
    s16 track_row;          /* the vertices are relative to this row's origin */
    s16 field_0e;           /* nonzero takes no skid marks */
} Sector;
_Static_assert(sizeof(Sector) == 0x10, "Sector stride");
#define sectors ((Sector *)U32_AT(0x800bf1c4u))
typedef struct {
    s16 first, last;
    s16 previous, next;
    s16 pit_forward, pit_reverse;
    s16 start_percent, length_percent;
} Route;
_Static_assert(sizeof(Route) == 0x10, "Route stride");
#define routes ((Route *)0x80121750u)
#define surface_grip S16S(0x8008946cu)
#define front_tire_new(row, difficulty) F32_AT(0x8013e290u + (u32)((s32)(row) * 8 + (s32)(difficulty) * 4))
#define rear_tire_new(row, difficulty) F32_AT(0x8013e2d0u + (u32)((s32)(row) * 8 + (s32)(difficulty) * 4))
typedef struct {
    f32 x, y, z, heading;
} PitPlace;
#define pit_place(circuit, index) \
    ((PitPlace *)(0x801e9eccu + (u32)((s32)(circuit) * 0x30 + (s32)(index) * 0x10)))

/* A race time; fields 1 to 3 are minutes, seconds and sixtieths. */
typedef struct {
    s16 field[4];
} RaceTime;

/* Race state. */
#define MODE_TIME_TRIAL 0
#define MODE_ARCADE 1
#define MODE_SINGLE_RACE 2
#define MODE_CHAMPIONSHIP 3
#define MODE_DEMO 4
#define player_count S16_AT(0x800ce6a4u)
#define viewport S16_AT(0x800ce6a6u)
#define viewport_vehicle S16_AT(0x800ce6a8u)
#define now_channel S16_AT(0x800ce6aau)
#define now_vehicle S16_AT(0x80098398u)
#define race_phase S16_AT(0x800ce6b0u)
#define phase_timer S16_AT(0x800ce6b2u)
#define race_mode S16_AT(0x800ce6b4u)
#define race_round S16_AT(0x800ce6bau)
#define checkpoint_index S16_AT(0x800ce76au)
#define checkpoint_lap_now S16_AT(0x800ce76cu)
#define arcade_time S16_AT(0x800ce76eu)
#define arcade_time_left S16_AT(0x800ce776u)
#define lap_count S16_AT(0x800ce78cu)
#define race_circuit S16_AT(0x800ce794u)
#define race_difficulty S16_AT(0x800ce79cu)
#define race_reversed S16_AT(0x800ce7a8u)
#define field_size S16_AT(0x800ce7acu)
#define pit_stops_enabled S16_AT(0x800ce7b0u)
#define demo_timer S16_AT(0x800ce780u)
#define pause_menu S16_AT(0x800ce808u)
#define split_layout S16_AT(0x800ce7bcu)
#define control_scheme(port) U16_AT(0x800a3a10u + (u32)((s32)(port) * 2))
#define rumble_ticks(port) S32_AT(0x800a3a30u + (u32)((s32)(port) * 4))
#define rumble_intensity(port) S32_AT(0x800a3a40u + (u32)((s32)(port) * 4))

/* Notices, one per channel, and the updates each stays on screen. */
#define notice S16S(0x800986aeu)
#define notice_ticks S16S(0x800986beu)
#define NOTICE_WRONG_WAY 2
#define NOTICE_CHECKPOINT 7
#define NOTICE_FINAL_LAP 15
#define NOTICE_LOW_FUEL 17
#define NOTICE_NO_FUEL 18
#define SOUND_WRONG_WAY 14
#define SOUND_LOW_FUEL 15
#define SOUND_WINNER 23
#define SOUND_CHECKPOINT 43
#define FULL_PITCH 0x7fff
#define CENTER_PAN 64

/* Camera tables, one entry per channel, relocated from 0x800A2D10 onward to
 * one 0x100-byte page each. Positions are world units; targets are world
 * units divided by 100 except in the intro. */
#define camera_view S16S(0x80900000u)
#define camera_distance ((u16 *)0x80900100u)
#define camera_heading S16S(0x80900200u)        /* degrees added to the car's course */
#define camera_ceiling S16S(0x80900300u)
#define camera_course_x F32S(0x80900400u)       /* smoothed direction of travel */
#define camera_course_z F32S(0x80900500u)
#define camera_x F32S(0x80900600u)
#define camera_y F32S(0x80900700u)
#define camera_z F32S(0x80900800u)
#define target_x F32S(0x80900900u)
#define target_y F32S(0x80900a00u)
#define target_z F32S(0x80900b00u)
#define camera_forward_z F32S(0x80900c00u)
#define camera_forward_x F32S(0x80900d00u)
#define camera_bearing S16S(0x80900e00u)        /* degrees */

/* Fixed scratch. The original keeps its locals and loop counters in globals
 * that other code also uses, so every one is stored as before. */
#define D_8009869C S16_AT(0x8009869cu)
#define part_index S16_AT(0x800986a0u)
#define D_800986A8 S16_AT(0x800986a8u)
#define viewport_port S16_AT(0x800986c8u)
#define counter S16_AT(0x800986d8u)
#define row S16_AT(0x800986e8u)
#define D_800986F8 S16_AT(0x800986f8u)
#define hits S16_AT(0x80098708u)
#define D_8009870A S16_AT(0x8009870au)
#define D_80098730 S16_AT(0x80098730u)
#define leader_channel S16_AT(0x80098736u)
#define scratch S16_AT(0x80098830u)
#define scratch_word S32_AT(0x80098840u)
#define from_waypoint S16_AT(0x800ce688u)
#define to_waypoint S16_AT(0x800ce68au)
#define reverse_waypoint S16_AT(0x800ce68cu)
#define work F32_AT(0x800ce790u)
#define work_b F32_AT(0x800ce798u)
#define angle F32_AT(0x800ce788u)
#define reach F32_AT(0x800ce7a0u)
#define sine F32_AT(0x800ce7c0u)
#define cosine F32_AT(0x800ce7c8u)
#define local_x F32_AT(0x8009884cu)
#define local_y F32_AT(0x80098890u)
#define local_z F32_AT(0x800988d8u)
#define delta_x F32_AT(0x800a2bb0u)
#define delta_y F32_AT(0x800a2bb4u)
#define delta_z F32_AT(0x800a2bb8u)
#define wall_x F32_AT(0x800988e4u)      /* a point on the wall, set by func_8005A7B0 */
#define wall_z F32_AT(0x80098cd0u)
#define along_x F32_AT(0x800a2bbcu)     /* unit direction of the wall */
#define along_z F32_AT(0x800a2bc4u)
#define tangent_x F32_AT(0x80098ef0u)
#define tangent_z F32_AT(0x80099190u)
#define near_x F32_AT(0x80098e58u)
#define near_y F32_AT(0x80098e98u)
#define near_z F32_AT(0x80098ec0u)

/* The original converts these floats to an unsigned word, which saturates a
 * negative value to all ones. */
static inline s32 to_unsigned(f32 value) {
    const s32 truncated = (s32)value;
    return truncated < 0 ? -1 : truncated;
}

/* The original bodies read only the low halfword of an s16 argument, and ROM
 * callers need not extend it. Replaced entries therefore take s32 and narrow. */

/* Ordered game services, named by the current recomp's symbol table. */
f32 func_80010ED4(s32 channel);
s32 func_80014100(s32 vehicle, s32 sector, f32 x, f32 z);
s32 func_80014AC0(s32 a, s32 b, s32 c);  /* local_x, local_z is outside edge a-b */
void func_80014390(void);   /* ground height under local_x, local_z into local_y */
/* Allocates a scene object and its parts; the new index, or -1 when full. */
s32 func_80011F70(u32 model, s32 flags, s32 channel, s32 category, u32 texture, s32 parent,
                  f32 x, f32 y, f32 z, s32 rotation_x, s32 rotation_y, s32 rotation_z);
void func_80014D50(s32 vehicle, s32 block);
void func_800170C4(s32 vehicle);
void func_8001EC1C(s16 vehicle);
void func_8002AE94(s32 event, s32 crossed);
void func_80037780(s32 vehicle);
void func_80037BC0(s32 vehicle);
f32 func_80037F5C(f32 along, f32 across); /* angle in degrees, 0..360 */
s32 func_8005A7B0(s32 sector);
void func_8005AC84(s32 vehicle);
void func_80066F84(s32 sound, f32 volume, s32 pitch, s32 pan, s32 effect);
void func_800671F8(s32 voice, s32 bank, f32 pitch, s32 volume, s32 priority);
void func_80067328(s32 voice, s32 echo);
f32 func_80075720(f32); /* square root */
f32 func_80075730(f32); /* sine */
f32 func_800758F0(f32); /* cosine */

/* Host seams, src/lambo_race_seams.cpp. Meaning and order:
 * docs/race-core-source.md. */
void lambo_race_seam(s32 request);
f32 lambo_race_camera_distance(f32 authored);
f32 lambo_race_camera_height(f32 authored);
s32 lambo_race_grid_slot(s32 entrant, s32 authored);
s32 lambo_scene_row_residual(u32 row_address, u32 axis);
s32 lambo_race_roster(void);    /* nonzero when the host filled the roster */

#endif
