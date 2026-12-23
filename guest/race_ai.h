#ifndef LAMBO_GUEST_RACE_AI_H
#define LAMBO_GUEST_RACE_AI_H

#include "race_world.h"

/* USA guest bindings of the computer driver, guest/race_ai.c. The names of the
 * tuning tables say what the driver does with each value. Layouts, evidence and
 * unknowns: docs/race-ai-source.md. */

/* A waypoint on the road ahead, five of them, stride 0x24. */
typedef struct {
    s16 waypoint;
    u8 unknown_02[10];
    f32 turn_share;         /* turn divided by 1, 2, 4 and 8 with distance */
    f32 turn;               /* degrees from the first direction, -180..180 */
    f32 direction_x, direction_z;   /* unit direction of the track */
    u8 unknown_1c[8];
} PathPoint;
_Static_assert(sizeof(PathPoint) == 0x24, "PathPoint stride");
_Static_assert(__builtin_offsetof(PathPoint, turn_share) == 0x0c, "turn share");
_Static_assert(__builtin_offsetof(PathPoint, direction_x) == 0x14, "direction");
#define path ((PathPoint *)0x800983c0u)
#define half_width point_c_x

/* ROM tuning tables, by difficulty and by circuit where given. */
#define CIRCUIT_ENTRY(base, size, difficulty, circuit) \
    ((base) + (u32)((s32)(difficulty) * (6 * (size)) + (s32)(circuit) * (size)))
#define look_ahead_step S16S(0x80089358u)       /* waypoints between path points */
#define steer_ahead(difficulty, circuit) S16_AT(CIRCUIT_ENTRY(0x80089364u, 2, difficulty, circuit))
#define lane_limit(difficulty, circuit) F32_AT(CIRCUIT_ENTRY(0x8008937cu, 4, difficulty, circuit))
#define circuit_lane_scale F32S(0x800893acu)
#define lane_wander F32S(0x800893c4u)           /* 16 entries, by Racer field_34 */
#define mistake_step S16S(0x80089404u)
#define mistake_length S16S(0x80089408u)
#define aim_lead(difficulty, circuit) F32_AT(CIRCUIT_ENTRY(0x80089410u, 4, difficulty, circuit))
#define steering_gain S16S(0x80089440u)
#define turn_speed F32S(0x80089444u)
#define turn_weight(step, difficulty) F32_AT(0x8008944cu + (u32)((s32)(step) * 8 + (s32)(difficulty) * 4))

/* ROM constants. */
#define HALF_TURN_DEGREES F64_AT(0x8008dd78u)
#define FULL_TURN_DEGREES F64_AT(0x8008dd80u)
#define SHARP_RIGHT F64_AT(0x8008dd88u)
#define SHARP_LEFT F64_AT(0x8008dd90u)
#define SMALLEST_SPEED F32_AT(0x8008dd98u)
#define PASS_X_SCALE F64_AT(0x8008dda0u)
#define PASS_Z_SCALE F64_AT(0x8008dda8u)
#define PASS_TIME F64_AT(0x8008ddb0u)
#define PASS_NEAREST F32_AT(0x8008ddb8u)
#define PASS_FARTHEST F32_AT(0x8008ddbcu)
#define TRACK_X_SCALE F64_AT(0x8008ddc0u)
#define TRACK_Z_SCALE F64_AT(0x8008ddc8u)
#define MISTAKE_ANGLE F64_AT(0x8008ddd0u)
#define INSIDE_LEFT F64_AT(0x8008ddd8u)
#define INSIDE_RIGHT F64_AT(0x8008dde0u)
#define BRAKE_ABOVE F64_AT(0x8008dde8u)
#define BRAKE_SCALE F64_AT(0x8008ddf0u)
#define EASE_ABOVE F64_AT(0x8008ddf8u)

/* Ordered game services. */
void func_80029DCC(void);
void func_8002A070(void);

/* Host seam: the throttle cap of a car that faces the wrong way. */
u32 lambo_ai_maneuver_cap_query(void);

#endif
