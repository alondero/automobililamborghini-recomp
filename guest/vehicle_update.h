#ifndef LAMBO_GUEST_VEHICLE_UPDATE_H
#define LAMBO_GUEST_VEHICLE_UPDATE_H
#include "pit_state.h"
#include "race_text.h"
#include "race_world.h"

/* USA guest bindings for the vehicle update body at 0x80019120. What other
 * sources use too is in guest_globals.h, and the vehicle and racer records in
 * race_records.h. Layouts and evidence: docs/vehicle-source.md. */

/* Steering that a stick position asks for, in degrees. */
#define expert_steering_curve S16S(0x80089174u)
#define novice_steering_curve S16S(0x800891f0u)
#define STEERING_CURVE_LAST 61
/* The share of it that is left while the car moves, by a tenth of the speed. */
#define steering_share_by_speed F32S(0x8008926cu)
#define SPEED_STEP F64_AT(0x8008d9e0u)                  /* 0.1 */

/* Semi-analog steering, by difficulty: a stick held to the side steers further
 * and further, from the start to the most. */
#define semi_most S16S(0x80089338u)                     /* 28, 35 degrees */
#define semi_start S16S(0x8008933cu)                    /* 10, 15 */
#define semi_step S16S(0x80089340u)                     /* 1, 3 */
#define semi_share F32S(0x80089344u)                    /* 0.1667, 0.25: degrees by stick unit before that */
#define semi_steering S16S(0x800a3a20u)                 /* the steering so far, by port */
#define FULL_PART_OF_WEAR F64_AT(0x8008d9d0u)           /* 0.4: worn front tires steer less */

#define finish_camera_distance S16S(0x8008934cu)        /* by player count */

#define DEGREES_TO_RADIANS F64_AT(0x8008d9d8u)
#define LEVEL_GROUND F64_AT(0x8008d9f0u)                /* 0.9998 */
/* The original has the half turn once for each place that uses it. */
#define HALF_TURN_PLAYER_IN F64_AT(0x8008d9e8u)
#define HALF_TURN_PLAYER_OUT F64_AT(0x8008d9f8u)
#define HALF_TURN_COMPUTER_IN F64_AT(0x8008da00u)
#define HALF_TURN_COMPUTER_OUT F64_AT(0x8008da20u)

/* Pit stops of computer cars: ten lengths in turn, more for the missing fuel,
 * and tires that are a little worse than new for novices. */
#define pit_stop_ticks S16S(0x801e9eb8u)
#define PIT_STOP_LENGTHS 10
#define TICKS_PER_FUEL_PERCENT F64_AT(0x8008da08u)      /* 1.35 */
#define NOVICE_FRONT_GRIP F64_AT(0x8008da10u)           /* 0.91 */
#define NOVICE_REAR_GRIP F64_AT(0x8008da18u)            /* 0.91 */

void update_player_tire_sounds(s16);
void update_engine(void);
void update_waypoint_progress(void);
void show_pressed_brake_part(void);
void show_released_brake_part(void);
void drive_computer_car(void);
#endif
