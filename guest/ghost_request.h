#ifndef LAMBO_GHOST_REQUEST_H
#define LAMBO_GHOST_REQUEST_H

/* What guest/ghost_car.c asks the host for. Shared with the host. */
enum ghost_request {
    GHOST_CATEGORY = 0,     /* of the car to drive against, or -1 without one */
    GHOST_TEXTURE = 1,      /* address of its see-through body, for Vehicle::model */
    GHOST_BODY = 2,         /* address of its parts, for spawn_object() */
    GHOST_POSE = 3          /* moves the object to this update's place; its opacity, 0 to 255, or -1 */
};

#endif
