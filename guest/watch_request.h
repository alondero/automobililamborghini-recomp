#ifndef LAMBO_GUEST_WATCH_REQUEST_H
#define LAMBO_GUEST_WATCH_REQUEST_H

/* Requests to the host for the replay and the photo mode, in a0 of lambo_watch(). Shared by
 * the guest source and src/lambo_replay_viewer_runtime.cpp. Values are append-only.
 * docs/ghosts-and-replay.md */
enum watch_request {
    WATCH_FRAME = 0,        /* once in each race frame: 1 when it shows a recorded moment */
    WATCH_OFFERED = 1,      /* the pause menu shows both entries */
    WATCH_REPLAY = 2,       /* the player chose one; it opens with the next WATCH_FRAME */
    WATCH_PHOTO = 3,
    WATCH_HOOD = 4,         /* the camera sits on the hood, and the places below are not used */
    WATCH_SECTOR = 5,       /* of the track, near the camera */
    WATCH_EYE_X = 6, WATCH_EYE_Y = 7, WATCH_EYE_Z = 8,              /* centimetres */
    WATCH_TARGET_X = 9, WATCH_TARGET_Y = 10, WATCH_TARGET_Z = 11,
    WATCH_ROLL = 12,        /* degrees, 0 to 360 */
    WATCH_ABOVE_GROUND = 13 /* WATCH_EYE_Y is the height over the ground */
};

#endif
