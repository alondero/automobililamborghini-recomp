#ifndef LAMBO_GUEST_PHYSICS_OPTIONS_H
#define LAMBO_GUEST_PHYSICS_OPTIONS_H

/* What guest/engine_update.c and guest/native_ticks.c ask before cars move, through
 * lambo_physics_option(). Shared with the host, src/lambo_physics.cpp. Values are
 * append-only: they cross the boundary in a0. Zero answers the original game for
 * each one. docs/physics-rate.md. */
enum physics_option {
    PHYSICS_STEP_SHIFT = 0,         /* log2 of the steps in an update: 0, 1 or 2 */
    PHYSICS_GRIP = 1,               /* percent added to the tire grip of a human car; may be negative */
    PHYSICS_GLANCING_WALLS = 2,     /* 1 makes a human car glance off walls */
    PHYSICS_TICK_SHIFT = 3          /* log2 of the ticks in an update: 0, 1 or 2; native_ticks.h */
};

#endif
