#ifndef LAMBO_GUEST_NATIVE_TICKS_H
#define LAMBO_GUEST_NATIVE_TICKS_H

#include "guest_globals.h"

/* A game update of 1/30 s, spread over 2 or 4 ticks. The first tick does all that an
 * update decides: the driver, the engine, the pits and the computer cars. Every tick
 * reads the players' controls, moves the cars and lets them touch. The last one does what
 * follows from the whole update: sounds, smoke, ranks, the pause menu, clocks, and the
 * counters of the displays. So anything that counts updates keeps its length to the
 * frame. docs/native-tick-rate.md.
 *
 * Fragile bridge: port memory 0x809015DC..0x80901F00, after the replay's words and before
 * racer storage, and 0x80914400..0x80914C00, after the vehicles.
 * - Layout: seven 32-bit integers, then from 0x80901600 one TickingCar for each vehicle
 *   record, and from 0x80914400 one DrawnCar for each, all in guest (big-endian) byte
 *   order. The host reads the first two integers (src/lambo_native_ticks.cpp) and writes
 *   none.
 * - Owner: the game thread. open_update() and close_tick() write the first three, the
 *   main loop the next two, draw_tick() and on_task_done() the sixth, run_race_tick() the
 *   last.
 * - Timing: between updates the first two are zero, and a save state is taken there. Of a
 *   car only the angle of its wheels lasts longer, and it counts only while it agrees with
 *   steering_demand.
 * - Failure: zero is the original game, in which one tick is the whole update.
 * - Evidence: docs/race-fields.md for the region, tests/test_native_tick_rate.cpp.
 * - Replacement: none while the original game and the ticks share the same source. */
#define TICK_SLOTS 2            /* graphics tasks that may be on their way at once */
#define NATIVE_RETRACES 2       /* an update lasts two retraces at every rate */

#ifdef LAMBO_GUEST_VANILLA
#define tick_shift 0
#define tick_number 0
static inline s32 is_first_tick(void) { return 1; }
static inline s32 is_last_tick(void) { return 1; }
static inline s16 tick_share(s16 change) { return change; }
static inline f32 tick_share_f32(f32 change) { return change; }
static inline f64 tick_share_f64(f64 change) { return change; }
static inline s32 picture_quarters(void) { return 4; }
static inline void steer_every_tick(void) {}
#else
#define tick_shift S32_AT(0x809015dcu)          /* log2 of the ticks of this update: 0, 1, 2 */
#define tick_number S32_AT(0x809015e0u)         /* the tick that runs, or that is next */
#define tick_step_shift S32_AT(0x809015e4u)     /* log2 of the physics steps of this update */
#define ticks_due S32_AT(0x809015e8u)
#define half_tick_due S32_AT(0x809015ecu)       /* 120 Hz: the tick between two retraces */
#define tick_pictures S32_AT(0x809015f0u)       /* pictures of ticks on their way to the screen */
#define ticks_undrawn S32_AT(0x809015f4u)       /* since the last picture, with this one */

/* What a car's physics leaves for the next tick. */
typedef struct {
    f32 held[6];                /* physics_rate.h */
    s16 steering;               /* of the drawn front wheels */
    s16 moves;                  /* enum car_moves, until the last tick of this update */
    f32 wheel_angle;            /* a steered car's front wheels; steering_demand without its fraction */
    f32 wheel_turn;             /* what this tick added to it */
} TickingCar;
_Static_assert(sizeof(TickingCar) == 0x24, "TickingCar stride");
#define TICKING_TABLE 0x80901600u               /* TickingCar for each vehicle record */
#define ticking ((TickingCar *)TICKING_TABLE)
enum car_moves { CAR_RESTS = 0, CAR_MOVES, CAR_IS_STEERED /* by a player, at every tick */ };
_Static_assert(TICKING_TABLE + VEHICLE_SLOTS * sizeof(TickingCar) <= RACER_TABLE, "ticks end before the racers");

/* A car while the picture of a tick is made: what raise_cars() changed, for lower_cars() to
 * put back. Only `ground` lasts longer, from the start of an update to its last picture. */
typedef struct {
    f32 height;
    f32 slope_x, slope_z;       /* what a unit along each axis adds to the height */
} Ground;
typedef struct {
    f32 height;
    f32 pitch_sin, pitch_cos;
    f32 roll_sin, roll_cos;
    Ground ground;              /* under the wheels when the update began */
} DrawnCar;
_Static_assert(sizeof(DrawnCar) == 0x20, "DrawnCar stride");
#define drawn ((DrawnCar *)0x80914400u)         /* between the vehicles and their parts */

static inline s32 is_first_tick(void) { return tick_number == 0; }
static inline s32 is_last_tick(void) { return tick_number == (1 << tick_shift) - 1; }

/* The part of a change per update that belongs to this tick. The parts add up to it. */
static inline s16 tick_share(s16 change) {
    return tick_shift == 0 ? change
        : (s16)((change * (tick_number + 1) >> tick_shift) - (change * tick_number >> tick_shift));
}
static inline f32 tick_share_f32(f32 change) {
    return tick_shift == 0 ? change : change / (f32)(1 << tick_shift);
}
static inline f64 tick_share_f64(f64 change) {
    return tick_shift == 0 ? change : change / (f64)(1 << tick_shift);
}

/* The quarters of an update that this picture adds to the last one. */
static inline s32 picture_quarters(void) {
    return tick_shift == 0 ? 4 : ticks_undrawn << (2 - tick_shift);
}

/* The driver of the car being updated holds its wheel at the later ticks too. */
static inline void steer_every_tick(void) {
    if (tick_shift != 0) ticking[now_vehicle].moves = CAR_IS_STEERED;
}

/* guest/native_ticks.c */
s32 wanted_tick_shift(void);    /* what the next update would use, from the race and the setting */
void open_update(void);
void close_tick(void);
void take_retrace(void);
s32 has_picture(void);
void raise_cars(void);          /* around the drawing of a tick's picture */
void lower_cars(void);
enum { NO_TICK, TICK_OPENS_UPDATE, TICK_CONTINUES };
s32 next_tick(void);

/* The rest of an update, one tick at a time. */
void continue_update(void);                     /* guest/game_states.c */
void run_race_tick(void);                       /* guest/game_flow.c */
void continue_vehicles(s16 first_vehicle);      /* guest/vehicle_update.c */
void continue_engine(void);                     /* guest/engine_update.c */
#endif

#endif
