#ifndef LAMBO_GUEST_CAMERA_ORBIT_H
#define LAMBO_GUEST_CAMERA_ORBIT_H

/* Parts of lambo_race_camera_orbit, shared with src/lambo_camera_control.cpp.
 * Every part is 0 when the player has not moved the camera. */
enum camera_orbit {
    CAMERA_ORBIT_YAW = 0,   /* degrees added to camera_heading */
    CAMERA_ORBIT_PITCH = 1, /* degrees; positive looks down on the target */
    CAMERA_ORBIT_ZOOM = 2   /* extra distance, as a fraction of the view's */
};

#endif
