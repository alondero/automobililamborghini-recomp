#ifndef LAMBO_GUEST_CAMERA_ORBIT_H
#define LAMBO_GUEST_CAMERA_ORBIT_H

/* Parts of lambo_race_camera_orbit, shared with src/lambo_camera_control.cpp.
 * Every part is 0 when the player has not moved the camera and the camera
 * settings are off. Values are append-only. */
enum camera_orbit {
    CAMERA_ORBIT_YAW = 0,   /* degrees added to camera_heading */
    CAMERA_ORBIT_PITCH = 1, /* degrees; positive looks down on the target */
    CAMERA_ORBIT_ZOOM = 2,  /* extra distance, as a fraction of the view's */
    CAMERA_SWAY = 3,        /* world units to the right of the view */
    CAMERA_LEAN = 4,        /* degrees added to the lean of the view */
    CAMERA_SHAKE_X = 5,     /* world units to the right */
    CAMERA_SHAKE_Y = 6,     /* world units up */
    CAMERA_MOUNT = 7,       /* one enum camera_mount, for the view inside the car */
    CAMERA_PART_COUNT = 8
};

/* Where the camera of the innermost view is fixed to the car. */
enum camera_mount {
    CAMERA_MOUNT_DRIVER = 0, /* the game's own place */
    CAMERA_MOUNT_HOOD = 1,
    CAMERA_MOUNT_BUMPER = 2,
    CAMERA_MOUNT_COUNT = 3
};

#endif
