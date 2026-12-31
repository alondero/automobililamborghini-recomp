#ifndef LAMBO_GUEST_LAUNCH_REQUEST_H
#define LAMBO_GUEST_LAUNCH_REQUEST_H

/* The developer warp and the quick race page: guest/game_states.c starts the race that
 * the host asks for. Shared by that source, src/lambo_warp.c and the tests. The numbers cross
 * the guest/host boundary. docs/game-states-source.md. */

/* The answer of lambo_frame_begin(). */
enum frame_order {
    FRAME_RUN = 0,
    FRAME_SKIP = 1,         /* do nothing this time */
    FRAME_LAUNCH = 2,       /* start the requested race, then go on */
    FRAME_RESTART = 3       /* start the running race again, then go on */
};

/* What lambo_launch_option() is asked for. The host has checked the ranges. */
enum launch_option {
    LAUNCH_PLAYERS = 0,     /* 1 to 4 */
    LAUNCH_CIRCUIT = 1,     /* from 0 */
    LAUNCH_LAPS = 2,
    LAUNCH_MODEL = 3,       /* of every player */
    LAUNCH_MODE = 4,        /* the game's race mode */
    LAUNCH_DIFFICULTY = 5,  /* 0, 1 or LAUNCH_KEEP */
    LAUNCH_REVERSED = 6,    /* 0, 1 or LAUNCH_KEEP */
    LAUNCH_MANUAL = 7,      /* gearbox of the first player: 0, 1 or LAUNCH_KEEP */
    LAUNCH_OPTION_COUNT = 8
};
enum { LAUNCH_KEEP = -1 };  /* leave the player's own choice */

#endif
