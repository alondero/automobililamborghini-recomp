#ifndef LAMBO_GUEST_VEHICLE_PHYSICS_H
#define LAMBO_GUEST_VEHICLE_PHYSICS_H

/* USA guest bindings for the vehicle physics body at 0x8001E01C. All accesses
 * compile for the big-endian MIPS guest and are never cast over host RDRAM. A
 * field named field_XX or a value named D_XXXXXXXX has a recovered width and
 * address only. Layouts, units and evidence: docs/vehicle-physics-source.md. */
typedef unsigned char u8;
typedef signed short s16;
typedef unsigned short u16;
typedef signed int s32;
typedef unsigned int u32;
typedef float f32;
typedef double f64;

#define S16_AT(address) (*(s16 *)(u32)(address))
#define S32_AT(address) (*(s32 *)(u32)(address))
#define F32_AT(address) (*(f32 *)(u32)(address))
#define F64_AT(address) (*(f64 *)(u32)(address))

/* Wheels 0 and 1 are the steered front pair, 2 and 3 the driven rear pair. */
#define WHEELS 4
#define FIRST_REAR_WHEEL 2

/* Vehicle record, stride 0x10C. */
typedef struct {
    u8 unknown_00[0x0e];
    s16 channel;            /* 1..4 human, 5 and above computer cars */
    u8 unknown_10[2];
    u16 category;           /* engine table row, docs/CAR_DIFFERENCES.md */
    f32 position_x, position_y, position_z;
    f32 field_20, field_24, field_28;   /* ground normal is (-20, 24, 28) */
    u8 unknown_2c[0x14];
    f32 field_40, field_44; /* unit facing pair, turned by the yaw step */
    u8 unknown_48[0x1c];
    f32 yaw_sin, yaw_cos;   /* yaw step of the previous update */
    f32 velocity_x, velocity_y, velocity_z;
    f32 field_78, field_7c, field_80;   /* scaled velocity change */
    u16 contact_flags;      /* bit 4 + wheel: the wheel touches the ground */
    s16 wheel_surface[WHEELS];
    u8 unknown_8e[2];
    s32 speed;
    f32 field_94;
    f32 field_98;           /* mean of the two rear wheel rates */
    s16 field_9c;           /* multiplied by engine_speed for drive */
    s16 engine_speed;
    f32 brake_demand;       /* 0..16, docs/analog-brake.md */
    u8 unknown_a4[4];
    s16 gear_state;
    s16 throttle_demand;
    s16 brake_latch;
    s16 field_ae;           /* nonzero disconnects the engine */
    u8 unknown_b0[2];
    s16 steering_demand;    /* degrees */
    u8 unknown_b4[0x14];
    s16 wheel_rate[WHEELS];
    f32 tire_grip[WHEELS];
    u8 unknown_e0[8];
    s16 suspension_travel[WHEELS];
    s16 wheel_load[WHEELS];
    f32 suspension_rate[WHEELS];
    u8 unknown_108[4];
} Vehicle;
_Static_assert(sizeof(Vehicle) == 0x10c, "Vehicle stride");
_Static_assert(__builtin_offsetof(Vehicle, position_x) == 0x14, "position");
_Static_assert(__builtin_offsetof(Vehicle, field_40) == 0x40, "facing");
_Static_assert(__builtin_offsetof(Vehicle, yaw_sin) == 0x64, "yaw");
_Static_assert(__builtin_offsetof(Vehicle, contact_flags) == 0x84, "contact");
_Static_assert(__builtin_offsetof(Vehicle, speed) == 0x90, "speed");
_Static_assert(__builtin_offsetof(Vehicle, brake_demand) == 0xa0, "brake demand");
_Static_assert(__builtin_offsetof(Vehicle, brake_latch) == 0xac, "brake latch");
_Static_assert(__builtin_offsetof(Vehicle, steering_demand) == 0xb2, "steering demand");
_Static_assert(__builtin_offsetof(Vehicle, wheel_rate) == 0xc8, "wheel rate");
_Static_assert(__builtin_offsetof(Vehicle, tire_grip) == 0xd0, "tire grip");
_Static_assert(__builtin_offsetof(Vehicle, suspension_travel) == 0xe8, "suspension");
_Static_assert(__builtin_offsetof(Vehicle, suspension_rate) == 0xf8, "suspension rate");

/* Racer record, stride 0x84. A surface of -1 means the wheel leaves no mark. */
typedef struct {
    u8 unknown_00[2];
    s16 status;             /* 1 after finishing */
    u8 unknown_04[0x44];
    f32 field_48;           /* added to tire grip */
    f32 field_4c;           /* scales the overall gear ratio */
    u8 unknown_50[2];
    s16 field_52;           /* set once a computer car's tires are worn */
    s16 tire_warning_delay; /* updates until the next worn-tire warning */
    s16 field_56;
    u8 unknown_58[0x0c];
    s16 spin_surface[2];    /* rear wheels only */
    f32 spin_amount[2];     /* rear wheels only */
    s16 slide_surface[WHEELS];
    u8 unknown_78[0x0c];
} Racer;
_Static_assert(sizeof(Racer) == 0x84, "Racer stride");
_Static_assert(__builtin_offsetof(Racer, field_48) == 0x48, "field_48");
_Static_assert(__builtin_offsetof(Racer, tire_warning_delay) == 0x54, "tire warning");
_Static_assert(__builtin_offsetof(Racer, spin_surface) == 0x64, "spin surface");
_Static_assert(__builtin_offsetof(Racer, slide_surface) == 0x70, "slide surface");

/* Relocated race tables: vehicles 0x800B69A8 -> 0x80910000 and racers
 * 0x800A5EE8 -> 0x80902000 (docs/race-fields.md). */
#define vehicles ((Vehicle *)0x80910000u)
#define racers ((Racer *)0x80902000u)

/* Working wheel records, stride 0x2C, rewritten for every vehicle. An
 * airborne wheel keeps the offset of the last grounded update. */
typedef struct {
    f32 offset_x, offset_y, offset_z;   /* world offset from the car origin */
    f32 radial_x, radial_y, radial_z;   /* the same offset, normalized */
    f32 side_x, side_y, side_z;         /* radial cross ground normal */
    f32 radial_speed, side_speed;       /* resulting wheel velocity */
} Wheel;
_Static_assert(sizeof(Wheel) == 0x2c, "Wheel stride");
#define wheels ((Wheel *)0x80098478u)

/* Engine table row, stride 0x34. */
typedef struct {
    u8 unknown_00[4];
    s16 upper_speed;
    u8 unknown_06[6];
    f32 final_ratio;
    f32 gear_ratio[9];
} Engine;
_Static_assert(sizeof(Engine) == 0x34, "Engine stride");
#define engines ((Engine *)0x8013e0f0u)

/* Tire smoke: 30 slots of 0x40 bytes for every channel, claimed by
 * func_800139DC, which returns the slot. */
typedef struct {
    s16 surface;
    u8 unknown_02[0x26];
    s32 drift_x, drift_y, drift_z;
    u8 unknown_34[0x0c];
} Smoke;
_Static_assert(sizeof(Smoke) == 0x40, "Smoke stride");
#define smoke_slot(channel, slot) \
    ((Smoke *)(0x800a4860u + (u32)((s32)(channel) * 0x780 + (s32)(slot) * 0x40)))

/* ROM tuning tables. Tables with two columns are indexed by difficulty. */
#define wheel_offset_x ((f32 *)0x80089110u)
#define wheel_offset_z ((f32 *)0x80089120u)
#define tire_floor ((f32 *)0x8008930cu)
#define front_slide_wear ((f32 *)0x80089314u)
#define rear_slide_wear ((f32 *)0x8008931cu)
#define rear_spin_wear ((f32 *)0x80089324u)
#define surface_grip ((s16 *)0x8008946cu)
#define front_tire_new(row, difficulty) F32_AT(0x8013e290u + (u32)((s32)(row) * 8 + (s32)(difficulty) * 4))
#define rear_tire_new(row, difficulty) F32_AT(0x8013e2d0u + (u32)((s32)(row) * 8 + (s32)(difficulty) * 4))

/* Race state. */
#define player_count S16_AT(0x800ce6a4u)
#define current_channel S16_AT(0x800ce6aau)
#define race_difficulty S16_AT(0x800ce79cu)
#define tire_wear_enabled S16_AT(0x800ce7b0u)   /* the pit-stop setting */

/* Notice shown to a channel, and the updates it stays. */
#define D_800986AE ((s16 *)0x800986aeu)
#define D_800986BE ((s16 *)0x800986beu)
#define NOTICE_WORN_TIRES 16
#define SOUND_WORN_TIRES 15

/* Rumble words, one per port (docs/rumble-triggers.md). */
#define rumble_ticks(port) S32_AT(0x800a3a30u + (u32)((s32)(port) * 4))
#define rumble_intensity(port) S32_AT(0x800a3a40u + (u32)((s32)(port) * 4))

/* Tire sound state for four players of four wheels. This body requests the
 * start and stop states; the audio update performs them. */
#define tire_sounds ((s16 *)0x800bf0c0u)
#define TIRE_SILENT 0
#define TIRE_SPIN_START 1
#define TIRE_SPIN_ON 2
#define TIRE_SPIN_STOP 3
#define TIRE_SLIDE_START 5
#define TIRE_SLIDE_ON 6
#define TIRE_SLIDE_STOP 7

/* Fixed scratch. The original keeps its locals and loop counters in globals
 * that other code also uses, so every one is stored as before. */
#define wheel S16_AT(0x800986d8u)
#define contact_bit S16_AT(0x8009870au)
#define engine_row S16_AT(0x800986e8u)
#define slot S16_AT(0x8009869cu)
#define rear_index S16_AT(0x80098708u)
#define scratch_half S16_AT(0x80098830u)
#define work F32_AT(0x800ce790u)
#define work_b F32_AT(0x800ce798u)
#define work_c F32_AT(0x800ce788u)
#define work_sin F32_AT(0x800ce7c0u)
#define work_cos F32_AT(0x800ce7c8u)

/* Vector rotated in place from car space to world space by func_80037780. */
#define local_x F32_AT(0x8009884cu)
#define local_y F32_AT(0x80098890u)
#define local_z F32_AT(0x800988d8u)
#define tangent_x F32_AT(0x80098ef0u)
#define tangent_y F32_AT(0x80098ef8u)
#define tangent_z F32_AT(0x80099190u)
#define normal_x F32_AT(0x8009b1e0u)
#define normal_y F32_AT(0x800a2ba8u)
#define normal_z F32_AT(0x800a2bacu)

/* Car velocity split along the ground plane and the ground normal. */
#define start_x F32_AT(0x800ce690u)
#define start_y F32_AT(0x800ce694u)
#define start_z F32_AT(0x800ce698u)
#define plane_x F32_AT(0x80098530u)
#define plane_y F32_AT(0x80098534u)
#define plane_z F32_AT(0x80098538u)
#define lift_x F32_AT(0x8009853cu)
#define lift_y F32_AT(0x80098540u)
#define lift_z F32_AT(0x80098544u)

/* Wheel under evaluation: velocity, rolling direction and sideways slip. */
#define wheel_x F32_AT(0x800a2bb0u)
#define wheel_y F32_AT(0x800a2bb4u)
#define wheel_z F32_AT(0x800a2bb8u)
#define steered_x F32_AT(0x800a2bbcu)
#define steered_y F32_AT(0x800a2bc0u)
#define steered_z F32_AT(0x800a2bc4u)
#define rolling_x F32_AT(0x80098548u)
#define rolling_y F32_AT(0x8009854cu)
#define rolling_z F32_AT(0x80098550u)
#define slide_x F32_AT(0x800988e4u)
#define slide_y F32_AT(0x80098ca8u)
#define slide_z F32_AT(0x80098cd0u)
#define grip F32_AT(0x80098394u)
#define load F32_AT(0x8009839cu)
#define travel_rate F32_AT(0x800983a0u)
#define gear_speed S16_AT(0x800983a4u)
#define gear_limit S16_AT(0x800983a6u)
#define rate F32_AT(0x800983a8u)
#define drive F32_AT(0x800983acu)
#define spin F32_AT(0x800983b8u)
#define roll_speed F32_AT(0x80098528u)
#define slide_speed F32_AT(0x8009852cu)

/* Load-transfer scratch at entry. */
#define facing_x F32_AT(0x8009b198u)
#define facing_z F32_AT(0x8009b1d0u)
#define front_load F32_AT(0x800ce814u)
#define rear_load F32_AT(0x80098690u)
#define load_share F32_AT(0x800ce804u)
#define old_facing_x F32_AT(0x80098e58u)
#define old_facing_z F32_AT(0x80098ec0u)

/* Constants stay at their ROM addresses. The original compiler emitted one
 * copy for every use, so equal values have separate names here. */
#define LEAN_X F64_AT(0x8008da28u)              /* -0.05 */
#define LEAN_Z F64_AT(0x8008da30u)              /* 0.05 */
#define LEAN_Y F64_AT(0x8008da38u)              /* 0.05 */
#define TRAVEL_SCALE F64_AT(0x8008da40u)        /* 0.000163 */
#define LOAD_SCALE F64_AT(0x8008da48u)          /* 0.0033 */
#define DAMPING_GROUND F64_AT(0x8008da50u)      /* 0.32 */
#define DAMPING_AIR F64_AT(0x8008da58u)         /* 0.45 */
#define BUMP_STOP_BOUNCE F64_AT(0x8008da60u)    /* -0.02 */
#define DROOP_STOP_BOUNCE F64_AT(0x8008da68u)   /* -0.1 */
#define REST_SPEED_SQUARED F64_AT(0x8008da70u)  /* 0.1 */
#define DRAG_X F64_AT(0x8008da78u)              /* 0.0003 */
#define DRAG_Y F64_AT(0x8008da80u)              /* 0.0003 */
#define DRAG_Z F64_AT(0x8008da88u)              /* 0.0003 */
#define FRONT_RADIANS F64_AT(0x8008da90u)       /* pi / 180 */
#define FRONT_SELF_STEER F64_AT(0x8008da98u)    /* 0.05 */
#define FRONT_RATE F64_AT(0x8008daa0u)          /* 14.694 */
#define FRONT_BRAKED_RATE F64_AT(0x8008daa8u)   /* 14.694 */
#define FRONT_SLIDE_WARNING F64_AT(0x8008dab0u) /* 0.84 */
#define FRONT_SLIDE_WORN F64_AT(0x8008dab8u)    /* 0.88 */
#define FRONT_SLIDE_MARK F64_AT(0x8008dac0u)    /* 0.96 */
#define FRONT_SLIDE_RUMBLE F64_AT(0x8008dac8u)  /* 0.98 */
#define FRONT_SLIDE_QUIET F64_AT(0x8008dad0u)   /* 0.955 */
#define FRONT_REST_QUIET F64_AT(0x8008dad8u)    /* 0.955 */
#define FRONT_ROLLING_DRAG F32_AT(0x8008dae0u)  /* 0.15 */
#define TRACTION_THIRD F64_AT(0x8008dae8u)      /* 0.333333 */
#define TRACTION_PERCENT F64_AT(0x8008daf0u)    /* 0.01 */
#define DRIVE_DIVISOR F32_AT(0x8008daf8u)       /* 14000 */
#define SPIN_WARNING F64_AT(0x8008db00u)        /* 0.84 */
#define SPIN_WORN F64_AT(0x8008db08u)           /* 0.88 */
#define SPIN_DRIVE_LOSS F64_AT(0x8008db10u)     /* 0.02 */
#define SPIN_DRIVE_LIMIT F64_AT(0x8008db18u)    /* 0.8 */
#define SPIN_DRIVE_FLOOR F32_AT(0x8008db20u)    /* 0.8 */
#define SPIN_MARK F64_AT(0x8008db28u)           /* 1.65 */
#define SPIN_SMOKE_DRIFT F32_AT(0x8008db30u)    /* -52428 */
#define SPIN_QUIET F64_AT(0x8008db38u)          /* 1.55 */
#define SPIN_RADIANS F64_AT(0x8008db40u)        /* pi / 180 */
#define REAR_RATE F64_AT(0x8008db48u)           /* 14.694 */
#define LIMITER_DROP F64_AT(0x8008db50u)        /* 0.03 */
#define LIMITED_RATE F64_AT(0x8008db58u)        /* 14.694 */
#define LATCH_DRAG F64_AT(0x8008db60u)          /* 0.7 */
#define REAR_BRAKED_RATE F64_AT(0x8008db68u)    /* 14.694 */
#define SPIN_GRIP_BASE F64_AT(0x8008db70u)      /* 2.6 */
#define REAR_SLIDE_WARNING F64_AT(0x8008db78u)  /* 0.84 */
#define REAR_SLIDE_WORN F64_AT(0x8008db80u)     /* 0.88 */
#define REAR_SLIDE_MARK F64_AT(0x8008db88u)     /* 0.96 */
#define REAR_SLIDE_RUMBLE F64_AT(0x8008db90u)   /* 0.98 */
#define REAR_SLIDE_QUIET F64_AT(0x8008db98u)    /* 0.955 */
#define REAR_REST_QUIET F64_AT(0x8008dba0u)     /* 0.955 */
#define REAR_ROLLING_DRAG F32_AT(0x8008dba8u)   /* 0.225 */
#define AIR_THROTTLE_RATE F64_AT(0x8008dbb0u)   /* 0.4 */
#define YAW_ARM_SQUARED F32_AT(0x8008dbb8u)     /* 26825 */
#define YAW_NEGATIVE F64_AT(0x8008dbc0u)        /* -0.01 */
#define DRIFT_POSITIVE F64_AT(0x8008dbc8u)      /* 0.052 */
#define YAW_POSITIVE F64_AT(0x8008dbd0u)        /* 0.01 */
#define DRIFT_NEGATIVE F64_AT(0x8008dbd8u)      /* -0.052 */
#define YAW_DEAD_POSITIVE F64_AT(0x8008dbe0u)   /* 0.00001 */
#define YAW_DEAD_NEGATIVE F64_AT(0x8008dbe8u)   /* -0.00001 */
#define SPEED_SCALE F64_AT(0x8008dbf0u)         /* 1.08 */
#define CHANGE_X F64_AT(0x8008dbf8u)            /* 0.00725 */
#define CHANGE_Y F64_AT(0x8008dc00u)            /* 0.00725 */
#define CHANGE_Z F64_AT(0x8008dc08u)            /* 0.00725 */

/* Ordered game services. */
s16 func_800139DC(s16 channel, s16, s32, s16, s32, s32 x, s32 y, s32 z, f32, f32, f32);
void func_80025834(s16 car);
void func_80037780(s16 car);
void func_80066F84(s32 sound, f32 volume, s32 pitch, s32 pan, s32 effect);
f32 func_80075720(f32); /* square root */
f32 func_80075730(f32); /* sine */
f32 func_800758F0(f32); /* cosine */

#endif
