#ifndef LAMBO_GUEST_RIVAL_OPTIONS_H
#define LAMBO_GUEST_RIVAL_OPTIONS_H

/* What the computer drivers and the drag of a car ask for, through
 * lambo_rival_option(). Shared with the host, src/lambo_rivals.cpp. Values are
 * append-only: they cross the boundary in a0. Zero answers the original game for
 * each one. docs/rivals.md. */
enum rival_option {
    RIVAL_PACE_MODE = 0,    /* enum rival_pace_mode */
    RIVAL_SKILL = 1,        /* percent above or below the normal driver, -50 to 20 */
    RIVAL_SLIPSTREAM = 2    /* 1 gives every car the slipstream of the car in front */
};

enum rival_pace_mode {
    RIVAL_PACE_ORIGINAL = 0,    /* the game's catch-up control */
    RIVAL_PACE_FAIR = 1,        /* each driver has one pace for the whole race */
    RIVAL_PACE_PACK = 2         /* a fair pace, a little faster or slower with the gap to a player */
};

#endif
