#ifndef LAMBO_GUEST_MIRROR_VIEW_H
#define LAMBO_GUEST_MIRROR_VIEW_H

#include "guest_globals.h"
#include "mirror_shape.h"

/* The rear-view mirror is a view of its own. Views and channels count from 1, so
 * entry 0 of the camera tables and of vehicle_of_channel is free for it. */
#define MIRROR_VIEW 0

/* What the mirror leaves of a frame's room for the 2D layer, and for the object it is
 * drawing. Measured: docs/rear-view-mirror.md. */
#define MIRROR_SPARE_MATRICES 40
#define MIRROR_SPARE_LIGHTS 2
#define MIRROR_SPARE_WORDS 2600

#ifdef LAMBO_GUEST_VANILLA
static inline s32 is_mirror_view(void) { return 0; }
static inline s32 is_mirror_full(void) { return 0; }
static inline void draw_mirror(void) {}
#else
static inline s32 is_mirror_view(void) {
    return viewport == MIRROR_VIEW && race_phase != PHASE_MENUS;
}

/* The mirror stops early in a frame that has no room for more of it. */
static inline s32 is_mirror_full(void) {
    return is_mirror_view() &&
           (matrix_index - (task_index * FRAME_MATRICES) > FRAME_MATRICES - MIRROR_SPARE_MATRICES ||
            light_count - (task_index * FRAME_LIGHTS) > FRAME_LIGHTS - MIRROR_SPARE_LIGHTS ||
            (display_list_cursor - (task_matrices + FRAME_LIST_START)) / 4 > FRAME_LIST_WORDS - MIRROR_SPARE_WORDS);
}

void draw_mirror(void);
#endif

#endif
