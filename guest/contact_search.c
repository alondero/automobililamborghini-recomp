#include "car_bodies.h"

/* Recovered USA contact search, runtime 0x8005DA60..0x8005DFF4,
 * 0x8005EC1C..0x8005F348, 0x8005F864..0x800601E4, 0x80063D80..0x800641E0 and
 * 0x80064B10..0x80064BCC. The car contact step calls solve_contacts once an
 * update: it finds the cars that overlap, sorts them into pairs and groups,
 * and turns a car that was hit towards its course.
 * Evidence: docs/contact-math-source.md. */

/* Body fields that car_bodies.h does not name yet. */
#define contact_timer(car) F32_AT(bodies[car].unknown_ac)   /* updates until a hit car may turn */
#define body_mode(car) S32_AT(bodies[car].unknown_c4 + 4)   /* always 0 */
#define body_spin(car) S32_AT(bodies[car].unknown_c4 + 8)   /* way the last hit turns it: -1, 0 or 1 */
#define visited field_bc

#define group_size S32_AT(0x800cf630u)      /* cars in `group` so far */
#define CONTACTS 24
#define CONTACT_WALL 1
#define CONTACT_PAIR 2
#define CONTACT_GROUP 4
#define TURNED_BY_CAR 2
#define TURN_DELAY 3.0f
#define HEIGHT_REACH 100.0f

#define TURN_DONE F64_AT(0x8008e6e0u)           /* 0.01 */
#define THREE_QUARTERS F32_AT(0x8008e6e8u)      /* of a turn */
#define SLOWEST F64_AT(0x8008e6f0u)             /* 0.01 */
#define SMALLEST_TURN F64_AT(0x8008e6f8u)       /* 0.01 */
#define QUARTER_LEFT F64_AT(0x8008e700u)
#define QUARTER_RIGHT F64_AT(0x8008e708u)
#define HALF_TURN_EXACT F64_AT(0x8008e710u)
#define FULL_TURN F32_AT(0x8008e718u)
#define BACKWARDS F32_AT(0x8008e71cu)           /* half a turn */
#define OTHER_WAY F32_AT(0x8008e720u)           /* half a turn */
#define REVERSE F32_AT(0x8008e750u)             /* half a turn */
#define TOUCHING F64_AT(0x8008e758u)            /* 0.01 */

void build_vector(f32 z, f32 x, f32 y, Flat *result);
f32 dot_product(Flat a, Flat b);          /* dot product */
f32 copy_sign(f32 size, f32 sign);      /* copies a sign */
void solve_car_contacts(void);                   /* solves the contacts */
void turn_car_to_course(s32 car, f32 z, f32 x);
void leading_end_heading(f32 *heading, s32 forwards);
void mark_group_contacts(s32 car, s32 count, s32 kind);
s32 walk_linked_contacts(s32 car, s32 count, s32 kind);
s32 walk_group_cars(s32 car, s32 count, s32 kind);
void find_overlapping_cars(void);
s32 cars_overlap(const Flat *first_corner, const Flat *second_corner, Flat *point, s32 *second_strikes);

static f32 sqrt_inline(f32 value) {
    f32 root;
    __asm__("sqrt.s %0, %1" : "=f"(root) : "f"(value));
    return root;
}

/* Finds and solves the contacts of this update. A car turns towards its course
 * three updates after its last contact. */
__attribute__((noinline, section(".recomp_patch")))
void solve_contacts(void) {
    for (s32 i = 0; i < BODIES; ++i) build_vector(0.0f, 0.0f, 0.0f, &bodies[i].push);
    find_overlapping_cars();
    for (s32 i = 0; i < field_size; ++i) {
        if (!(0.0 < (f64)contact_timer(i))) continue;
        contact_timer(i) = (f32)((f64)contact_timer(i) - 1.0);
        if (!((f64)contact_timer(i) <= 0.0) || bodies[i].turned == 0) continue;
        turn_car_to_course(i, bodies[i].velocity.z, bodies[i].velocity.x);
        if ((f64)absolute_value(bodies[i].yaw) < TURN_DONE) bodies[i].turned = 0;
        contact_timer(i) = 0.0f;
    }
    solve_car_contacts();
}

/* Turn that brings a car's heading in line with its course, forwards or
 * backwards, whichever is nearer. When the hit turned the car the other way, it
 * goes that way round and ends up facing the opposite direction. */
static f32 turn_to_course(s32 car, f32 z, f32 x) {
    if (!(SLOWEST < (f64)sqrt_inline(z * z + x * x))) return 0.0f;
    f32 course = direction_angle(x, z);
    f32 heading = bodies[car].heading;
    leading_end_heading(&heading, bodies[car].forwards);
    if (!(SMALLEST_TURN < (f64)absolute_value(heading - course))) return 0.0f;

    const f32 left = (f32)((f64)heading - QUARTER_LEFT);
    const f32 right = (f32)((f64)heading + QUARTER_RIGHT);
    if (HALF_TURN_EXACT < (f64)absolute_value(heading - course))
        course -= copy_sign(FULL_TURN, course);
    /* The offset keeps both sides of the two comparisons positive. */
    const f32 offset = THREE_QUARTERS;
    const f32 from_left = left + offset, course_left = course + offset;
    const f32 from_right = offset - right, course_right = offset - course;
    if (!(from_left <= course_left && from_right <= course_right))
        course -= copy_sign(BACKWARDS, course);
    const f32 turn = course - heading;
    if (body_spin(car) != 0 && (s32)copy_sign(1.0f, turn) != body_spin(car))
        return turn - copy_sign(OTHER_WAY, turn);
    return turn;
}

/* Sets the turn of a car after a contact. */
__attribute__((noinline, section(".recomp_patch")))
void turn_car_to_course(s32 car, f32 z, f32 x) {
    bodies[car].yaw = turn_to_course(car, z, x);
    body_spin(car) = 0;
}

/* Heading of the end that leads: turned round for a car that rolls back. */
__attribute__((noinline, section(".recomp_patch")))
void leading_end_heading(f32 *heading, s32 forwards) {
    if (forwards == 0) *heading -= copy_sign(REVERSE, *heading);
}

/* The original repeats the walk while its result is not 0, but it always is. */
__attribute__((noinline, section(".recomp_patch")))
void mark_group_contacts(s32 car, s32 count, s32 kind) {
    walk_linked_contacts(car, count, kind);
}

/* Raises the kind of every contact that links to a car. Returns 0. */
__attribute__((noinline, section(".recomp_patch")))
s32 walk_linked_contacts(s32 car, s32 count, s32 kind) {
    for (s32 i = 0; i < count; ++i) {
        Contact *const contact = &contacts[i];
        if (contact->first == car && contact->kind > 0 && contact->kind < kind) {
            contact->kind = kind;
            walk_linked_contacts(contact->second, count, kind);
        }
        if (contact->second == car && contact->kind > 0 && contact->kind < kind) {
            contact->kind = kind;
            walk_linked_contacts(contact->first, count, kind);
        }
    }
    return 0;
}

/* Lists the cars that touch a car, directly or through others, and gives their
 * contacts a new kind. */
__attribute__((noinline, section(".recomp_patch")))
void list_group_cars(s32 car, s32 count, s32 kind, s32 *result) {
    group_size = 0;
    walk_group_cars(car, count, kind);    /* repeated while not 0 in the original */
    *result = group_size;
}

/* Handles one end of a contact for the walk below. */
static void gather(Contact *contact, s32 self, s32 other, s32 count, s32 kind) {
    if (!bodies[self].visited) {
        bodies[self].visited = 1;
        group[group_size] = self;
        ++group_size;
    }
    contact->kind = kind;
    if (!bodies[other].visited) walk_group_cars(other, count, kind);
}

/* Adds a car and the ones it touches to the group. Returns 0. */
__attribute__((noinline, section(".recomp_patch")))
s32 walk_group_cars(s32 car, s32 count, s32 kind) {
    for (s32 i = 0; i < count; ++i) {
        Contact *const contact = &contacts[i];
        if (contact->first == car && contact->kind != CONTACT_WALL)
            gather(contact, contact->first, contact->second, count, kind);
        if (contact->second == car && contact->kind != CONTACT_WALL)
            gather(contact, contact->second, contact->first, count, kind);
    }
    return 0;
}

static s32 cars_near(s32 first, s32 second) {
    const Flat apart = vector_difference(bodies[second].position, bodies[first].position);
    const f32 gap = vector_length(apart) - (bodies[first].radius + bodies[second].radius);
    return (f64)gap < TOUCHING &&
           absolute_value(bodies[first].position.y - bodies[second].position.y) < HEIGHT_REACH;
}

static void mark_hit(s32 car) {
    contact_timer(car) = TURN_DELAY;
    bodies[car].turned = TURNED_BY_CAR;
    body_spin(car) = 0;
}

/* Kind of a new contact by what else a car touches. */
static void classify(s32 index, s32 car, s32 touches) {
    if (touches >= 2) {
        mark_group_contacts(car, index + 1, CONTACT_GROUP);
        contacts[index].kind = CONTACT_GROUP;
    } else {
        contacts[index].kind = CONTACT_PAIR;
    }
}

/* Finds the cars that overlap. The original has a second loop for cars at a
 * wall; its test was replaced by a constant 0, so it never adds a contact. */
__attribute__((noinline, section(".recomp_patch")))
void find_overlapping_cars(void) {
    s32 touches[BODIES];
    s32 found = 0;
    for (s32 i = 0; i < field_size; ++i) {
        touches[i] = 0;
        bodies[i].visited = 0;
    }
    for (s32 first = 0; first < field_size - 1; ++first) {
        for (s32 second = first + 1; second < field_size; ++second) {
            Contact *const contact = &contacts[found];
            s32 first_strikes;
            if (!cars_near(first, second) ||
                !cars_overlap(bodies[second].corner, bodies[first].corner, &contact->point, &first_strikes)) {
                build_vector(0.0f, 0.0f, 0.0f, &bodies[first].shift);
                build_vector(0.0f, 0.0f, 0.0f, &bodies[second].shift);
                continue;
            }
            contact->first = first;
            contact->second = second;
            contact->striker = first_strikes ? first : second;
            mark_hit(first);
            mark_hit(second);
            ++touches[first];
            ++touches[second];
            /* The second call can undo the group mark of the first one. */
            classify(found, first, touches[first]);
            classify(found, second, touches[second]);
            /* A full list ends the search without a new contact_count. */
            if (++found >= CONTACTS) return;
        }
    }
    for (s32 i = 0; i < field_size; ++i) bodies[i].visited = 0;
    contact_count = found;
}

/* First corner of one car inside the four sides of another, or -1. */
static s32 corner_inside(const Flat *corner, const Flat *shape) {
    for (s32 i = 0; i < WHEELS; ++i) {
        s32 side = 0;
        for (; side < WHEELS; ++side) {
            const s32 next = side != WHEELS - 1 ? side + 1 : 0;
            const Flat edge = vector_difference(shape[next], shape[side]);
            const Flat inwards = vector_difference(corner[i], shape[side]);
            if ((f64)dot_product(inwards, edge) <= 0.0) break;
        }
        if (side == WHEELS) return i;
    }
    return -1;
}

/* Do two cars overlap? Gives the corner that is inside the other car, and
 * whether it belongs to the second one. */
__attribute__((noinline, section(".recomp_patch")))
s32 cars_overlap(const Flat *first_corner, const Flat *second_corner, Flat *point, s32 *second_strikes) {
    s32 inside = corner_inside(second_corner, first_corner);
    if (inside >= 0) {
        *point = second_corner[inside];
        *second_strikes = 1;
        return 1;
    }
    inside = corner_inside(first_corner, second_corner);
    if (inside >= 0) {
        *point = first_corner[inside];
        *second_strikes = 0;
        return 1;
    }
    *second_strikes = -1;
    return 0;
}

/* Forgets every contact before a race. */
__attribute__((noinline, section(".recomp_patch")))
void clear_contacts(void) {
    for (s32 i = 0; i < BODIES; ++i) {
        contact_timer(i) = 0.0f;
        bodies[i].visited = 0;
        bodies[i].turned = 0;
        body_spin(i) = 0;
        body_mode(i) = 0;
    }
}
