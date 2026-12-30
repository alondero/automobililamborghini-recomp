#ifndef LAMBO_GUEST_CAMERA_MOUNT_H
#define LAMBO_GUEST_CAMERA_MOUNT_H

/* What the race cameras and the scene builder must agree on: whether a player looks
 * back, and where the view inside the car sits. Include after race_world.h. */
#define BUTTONS_LOOK_BACK (BUTTON_C_UP | BUTTON_C_LEFT)

static inline s32 is_channel_looking_back(s32 channel) {
    return racers[channel].status == RACER_RUNNING &&
           (controller_pads[channel - 1].buttons & BUTTONS_LOOK_BACK) != 0 &&
           race_mode != MODE_DEMO;
}

/* One enum camera_mount. Looking back and the title screen's demo are always from the
 * driver's place. The host keeps the mount of the last race. */
static inline s32 camera_mount_of(s32 channel) {
    const s32 mount = (s32)lambo_race_camera_orbit(channel, CAMERA_MOUNT);
    if (mount == CAMERA_MOUNT_DRIVER || race_mode == MODE_DEMO || is_channel_looking_back(channel)) return CAMERA_MOUNT_DRIVER;
    return mount;
}

#endif
