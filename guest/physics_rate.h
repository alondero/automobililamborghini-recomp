#ifndef LAMBO_GUEST_PHYSICS_RATE_H
#define LAMBO_GUEST_PHYSICS_RATE_H

#include "host_settings.h"

/* Steps of the physics and movement bodies in one game update.
 * guest/engine_update.c repeats both bodies 1, 2 or 4 times. The vehicle record
 * always holds units per update, so the rest of the game sees no difference;
 * only what a body adds to it is divided here. With one step every helper gives
 * its argument back unchanged, which keeps the original arithmetic.
 *
 * Fragile bridge: four fixed words of port memory, 0x80901450..0x80901460, after
 * the brake history and before racer storage.
 * - Layout: 32-bit signed integers in guest (big-endian) byte order. Only guest code
 *   uses them, through S32_AT; the host answers lambo_physics_option() instead.
 * - Owner: the game thread. func_8002622C sets them before the steps of one car and
 *   clears them after, in the race update. Nothing else writes them.
 * - Timing: valid only inside that call. They are in the race snapshot region, and a
 *   snapshot is taken between updates, so it always holds zeros.
 * - Failure: zero is the original game, so a body that is called on its own, or
 *   without the port's answers, runs one original step. The host answers only the
 *   shifts 0 to 2; nothing here checks a larger one.
 * - Evidence: docs/vehicle-source.md for the region, docs/physics-rate.md for use.
 * - Replacement: arguments of the two bodies, once no hook or caller needs their
 *   original signature. */
#define physics_step_shift S32_AT(0x80901450u)  /* log2 of the steps: 0, 1, 2 */
#define physics_steps_left S32_AT(0x80901454u)  /* after this one, in this update */

/* Opt-in tuning of human cars; all zero for the original. */
#define tuning_grip S32_AT(0x80901458u)         /* percent added to tire grip, or below zero taken away */
#define tuning_walls S32_AT(0x8090145cu)        /* 1 glances off walls */

/* Countdowns, sounds and smoke belong to the update, not to the step. */
static inline s32 is_last_step(void) { return physics_steps_left == 0; }

/* The part of a change per update that belongs to one step. */
static inline f32 for_step(f32 change) {
    return physics_step_shift == 0 ? change : change / (f32)(1 << physics_step_shift);
}
static inline f64 for_step_f64(f64 change) {
    return physics_step_shift == 0 ? change : change / (f64)(1 << physics_step_shift);
}

/* A change over one step, in units per update. */
static inline f32 per_update(f32 change) {
    return physics_step_shift == 0 ? change : change * (f32)(1 << physics_step_shift);
}
static inline f64 per_update_f64(f64 change) {
    return physics_step_shift == 0 ? change : change * (f64)(1 << physics_step_shift);
}

static inline f64 step_root(f64 value) {
    f64 root;
    __asm__("sqrt.d %0, %1" : "=f"(root) : "f"(value));
    return root;
}

/* The loss for one step whose repetition loses `loss` of a value per update. */
static inline f64 loss_for_step(f64 loss) {
    f64 kept = 1.0 - loss;
    if (physics_step_shift == 0) return loss;
    for (s32 i = 0; i < physics_step_shift; ++i) kept = step_root(kept);
    return 1.0 - kept;
}

/* A tire that holds removes all its slip in one update, so in a steady corner its
 * slip falls from one update's turn to nothing: half of it on average. A step
 * removes 2 / (steps + 1) of the slip, which keeps that average, and with it the
 * speed that a corner costs. */
static inline f32 slip_for_step(f32 slip) {
    return physics_step_shift == 0 ? slip : slip * 2.0f / (f32)((1 << physics_step_shift) + 1);
}

/* The slip that brakes and the engine limit must ask for, so that the steps of one
 * update together remove `slip`. */
static inline f64 slip_to_ask(f64 slip) {
    return physics_step_shift == 0 ? slip
        : slip * (f64)((1 << physics_step_shift) + 1) / (f64)(2 << physics_step_shift);
}

/* Turns the sine and cosine of an angle per update into those for one step. The
 * angle is below a quarter turn. */
static inline void turn_for_step(f32 *turn_sine, f32 *turn_cosine) {
    for (s32 i = 0; i < physics_step_shift; ++i) {
        const f64 half_cosine = step_root((1.0 + (f64)*turn_cosine) * 0.5);
        *turn_sine = (f32)((f64)*turn_sine / (2.0 * half_cosine));
        *turn_cosine = (f32)half_cosine;
    }
}

#endif
