#ifndef LAMBO_GUEST_VEHICLE_PHYSICS_H
#define LAMBO_GUEST_VEHICLE_PHYSICS_H

/* USA guest bindings for the vehicle physics body at 0x8001E01C. What
 * other sources use too is in guest_globals.h, and the vehicle and racer
 * records in race_records.h. Layouts, units and evidence: docs/vehicle-physics-source.md. */

#include "race_world.h"

/* Wheels 0 and 1 are the steered front pair, 2 and 3 the driven rear pair. */
#define FIRST_REAR_WHEEL 2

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

#define NOTICE_WORN_TIRES 16
#define SOUND_WORN_TIRES 15

/* Tire sound state for four players of four wheels. This body requests the
 * start and stop states; the audio update performs them. */
#define TIRE_SILENT 0
#define TIRE_SPIN_START 1
#define TIRE_SPIN_ON 2
#define TIRE_SPIN_STOP 3
#define TIRE_SLIDE_START 5
#define TIRE_SLIDE_ON 6
#define TIRE_SLIDE_STOP 7

/* Fixed scratch. The original keeps its locals and loop counters in globals
 * that other code also uses, so every one is stored as before. */
#define wheel counter
#define contact_bit fourth_index
#define engine_row row
#define slot scratch_vehicle
#define rear_index hits
#define scratch_half scratch
#define work_c angle
#define work_sin sine
#define work_cos cosine

/* Vector rotated in place from car space to world space by func_80037780. */
#define normal_x frame_up_x
#define normal_y frame_up_y
#define normal_z frame_up_z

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
#define wheel_x delta_x
#define wheel_y delta_y
#define wheel_z delta_z
#define steered_x along_x
#define steered_y F32_AT(0x800a2bc0u)
#define steered_z along_z
#define rolling_x F32_AT(0x80098548u)
#define rolling_y F32_AT(0x8009854cu)
#define rolling_z F32_AT(0x80098550u)
#define slide_x wall_x
#define slide_y vector_y
#define slide_z wall_z
#define grip F32_AT(0x80098394u)
#define load F32_AT(0x8009839cu)
#define travel_rate F32_AT(0x800983a0u)
#define rate F32_AT(0x800983a8u)
#define drive F32_AT(0x800983acu)
#define spin wheel_spin
#define roll_speed F32_AT(0x80098528u)
#define slide_speed F32_AT(0x8009852cu)

/* Load-transfer scratch at entry. */
#define entry_facing_x frame_x
#define entry_facing_z frame_z
#define front_load F32_AT(0x800ce814u)
#define rear_load F32_AT(0x80098690u)
#define load_share F32_AT(0x800ce804u)
#define old_facing_x near_x
#define old_facing_z near_z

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

#endif
