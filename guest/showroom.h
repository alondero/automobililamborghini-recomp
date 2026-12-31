#ifndef LAMBO_GUEST_SHOWROOM_H
#define LAMBO_GUEST_SHOWROOM_H

/* The questions of lambo_showroom(). Shared by guest/showroom.c and the host.
 * docs/showroom.md. */
enum showroom_part {
    SHOWROOM_OPEN = 0,          /* above 0: the car screen is the showroom */
    SHOWROOM_EYE_X = 1,         /* the camera, in metres from the car's middle */
    SHOWROOM_EYE_Y = 2,
    SHOWROOM_EYE_Z = 3,
    SHOWROOM_TURN = 4,          /* of the turntable, in degrees, 0 to 360 */
    SHOWROOM_PART_COUNT = 5
};

#endif
