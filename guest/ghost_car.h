#ifndef LAMBO_GUEST_GHOST_CAR_H
#define LAMBO_GUEST_GHOST_CAR_H

#include "types.h"

/* The port's ghost: a car of an earlier lap, drawn over the scene of a time trial. It is
 * in neither object list and has no channel, so nothing that moves, ranks or collides
 * cars can find it. docs/ghosts-and-replay.md */
#ifdef LAMBO_GUEST_VANILLA
static inline void add_ghost_car(void) {}
static inline void draw_ghost_car(void) {}
#else
void add_ghost_car(void);       /* the last object of a race */
void draw_ghost_car(void);      /* after the rest of a view's world */
#endif

#endif
