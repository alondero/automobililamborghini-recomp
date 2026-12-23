#ifndef LAMBO_GUEST_RACE_SEAM_H
#define LAMBO_GUEST_RACE_SEAM_H

/* Requests sent by guest/race_setup.c, guest/race_camera.c,
 * guest/object_lists.c, guest/sky.c and guest/sun_flare.c through
 * lambo_race_seam(). Shared by the guest source, the host switch in
 * src/lambo_race_seams.cpp and the tests. Values are append-only: they cross
 * the guest/host boundary in a0. Meaning and order: docs/race-core-source.md. */
enum race_seam {
    RACE_SEAM_SETUP_BEGIN = 0,
    RACE_SEAM_FIELD_COUNT = 1,
    RACE_SEAM_TRACK_LOADED = 2,
    RACE_SEAM_GRID_BEGIN = 3,
    RACE_SEAM_GRID_END = 4,
    RACE_SEAM_CAMERA_DONE = 5,
    RACE_SEAM_SCENE_RESET = 6,
    /* 7 and 8 were the flare bracket, which guest/sun_flare.c now writes itself. */
    RACE_SEAM_SKY_BEGIN = 9,
    RACE_SEAM_SKY_END = 10,
    RACE_SEAM_COUNT = 11
};

#endif
