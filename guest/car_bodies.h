#ifndef LAMBO_GUEST_CAR_BODIES_H
#define LAMBO_GUEST_CAR_BODIES_H

#include "race_world.h"

/* Car bodies and contacts of the car-to-car contact step, shared by
 * guest/car_contact.c and guest/contact_solver.c. */

/* Vectors here are in z, x, y order; y is always 0. */
typedef struct {
    f32 z, x, y;
} Flat;
typedef struct {
    u8 unknown_00[0x0c];
    Flat position;
    Flat velocity;
    Flat push;              /* velocity change from the contacts */
    f32 heading;            /* radians */
    f32 yaw;                /* turn for the next update, radians */
    Flat corner[WHEELS];    /* the wheels, last one first */
    u8 unknown_68[0x30];
    f32 unknown_98, unknown_9c, unknown_a0;    /* only ever cleared */
    s32 turned;             /* nonzero keeps the yaw of the last contact */
    f32 mass;
    f32 contact_timer;      /* updates until a hit car may turn */
    Flat wall_direction;
    s32 visited;            /* the group walk has been here */
    s32 forwards;
    u8 unknown_c4[4];
    s32 mode;               /* always 0 */
    s32 spin;               /* way the last hit turns it: -1, 0 or 1 */
    f32 radius;
    Flat shift;             /* moves the whole group; y marks a car the group step moved */
} Body;
_Static_assert(sizeof(Body) == 0xe0, "Body stride");
_Static_assert(__builtin_offsetof(Body, heading) == 0x30, "heading");
_Static_assert(__builtin_offsetof(Body, unknown_98) == 0x98, "unknown_98");
_Static_assert(__builtin_offsetof(Body, turned) == 0xa4, "turned");
_Static_assert(__builtin_offsetof(Body, visited) == 0xbc, "visited");
_Static_assert(__builtin_offsetof(Body, radius) == 0xd0, "radius");
_Static_assert(__builtin_offsetof(Body, shift) == 0xd4, "shift");
#define bodies ((Body *)0x800ce830u)
#define BODIES 16

typedef struct {
    s32 striker;            /* the car whose corner is in the other */
    Flat point;
    s32 first, second;      /* the two cars */
    s32 kind;
} Contact;
_Static_assert(sizeof(Contact) == 0x1c, "Contact stride");
#define contacts ((Contact *)0x800cf638u)
#define contact_count S32_AT(0x800cf8d8u)

/* Cars that touch each other; list_group_cars fills it for one of them. */
#define group ((s32 *)0x800cf8e0u)

f32 direction_angle(f32 x, f32 z);            /* angle of a direction, radians */
f32 absolute_value(f32 value);               /* absolute value */
Flat vector_difference(Flat from, Flat to);     /* to - from */
f32 vector_length(Flat vector);             /* length */
void list_group_cars(s32 car, s32 count, s32 mode, s32 *result);

#endif
