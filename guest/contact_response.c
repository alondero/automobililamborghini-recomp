#include "car_bodies.h"

/* Recovered USA answer of one car to a contact, runtime 0x8005DFF4..0x8005E104,
 * 0x8005E2A0..0x8005EC1C, 0x80061C54..0x800620FC, 0x80062E60..0x80062EE8 and
 * 0x80063158..0x800631F8: do two cars approach, the velocities after the hit,
 * the way a car turns, and the move apart. guest/contact_solver.c calls them.
 * Evidence: docs/contact-math-source.md. */

/* Body fields that car_bodies.h does not name yet. */
#define body_mode(car) S32_AT(bodies[car].unknown_c4 + 4)   /* always 0 */
#define body_spin(car) S32_AT(bodies[car].unknown_c4 + 8)   /* way the last hit turns it: -1, 0 or 1 */

#define SLOWEST_TURN F64_AT(0x8008e728u)    /* 0.01 */
#define NO_SIDE F32_AT(0x8008e730u)         /* -10000000000 */
#define SHORTEST_LEVER F64_AT(0x8008e738u)  /* 0.01 */
#define FRONTAL F64_AT(0x8008e740u)         /* 0.894, the cosine of 26.6 degrees */
#define UPWARDS F64_AT(0x8008e748u)         /* 0.01 */
#define FIRST_BOUNCE F64_AT(0x8008e7a0u)    /* 0.3 */
#define FIRST_TAKES F64_AT(0x8008e7a8u)     /* 1.3 */
#define SECOND_BOUNCE F64_AT(0x8008e7b0u)   /* 0.3 */
#define SECOND_TAKES F64_AT(0x8008e7b8u)    /* 1.3 */
#define SLOWEST_Z F64_AT(0x8008e7c0u)       /* 0.01 */
#define SLOWEST_X F64_AT(0x8008e7c8u)       /* 0.01 */

void build_vector(f32 z, f32 x, f32 y, Flat *result);
void store_vector(Flat from, Flat *to);
void normalize_vector(Flat *vector);           /* to length 1 */
f32 dot_product(Flat a, Flat b);          /* dot product */
Flat cross_product(Flat a, Flat b);         /* cross product */
Flat hit_side_direction(s32 second, s32 first, s32 striker, Flat apart);
void find_hit_spin(s32 car, Flat point, f32 z, f32 x, s32 *spin);

static f32 sqrt_inline(f32 value) {
    f32 root;
    __asm__("sqrt.s %0, %1" : "=f"(root) : "f"(value));
    return root;
}

/* Finds which way a hit turns a car; the turn itself starts at 0. */
__attribute__((noinline, section(".recomp_patch")))
void start_hit_turn(s32 car, s32 contact, s32 turn, f32 z, f32 x) {
    if (SLOWEST_TURN < (f64)sqrt_inline(z * z + x * x) && turn != 0)
        find_hit_spin(car, contacts[contact].point, z, x, &body_spin(car));
    bodies[car].yaw = 0.0f;
}

/* Do two cars with this relative speed approach? The loose test is for a pair,
 * the strict one, which also counts a speed of 0, for a group. */
__attribute__((noinline, section(".recomp_patch")))
s32 cars_approach(s32 first, s32 second, s32 contact, f32 z, f32 x, s32 pair) {
    const Flat apart = vector_difference(bodies[second].position, bodies[first].position);
    Flat speed;
    build_vector(z, x, 0.0f, &speed);
    const Flat side = hit_side_direction(second, first, contacts[contact].striker, apart);
    if (pair != 0)
        return (f64)dot_product(apart, speed) < 0.0 || (f64)dot_product(side, speed) < 0.0;
    return (f64)dot_product(side, speed) <= 0.0;
}

/* Outward direction of the hit side: of the car that was struck, the side that
 * points most along `apart`. */
__attribute__((noinline, section(".recomp_patch")))
Flat hit_side_direction(s32 second, s32 first, s32 striker, Flat apart) {
    const Flat *const corner = bodies[striker != second ? second : first].corner;
    Flat up, best = {0.0f, 0.0f, 0.0f};
    f32 most = NO_SIDE;
    build_vector(0.0f, 0.0f, 1.0f, &up);
    for (s32 i = 0; i < WHEELS; ++i) {
        const s32 next = i != WHEELS - 1 ? i + 1 : 0;
        Flat side = cross_product(vector_difference(corner[i], corner[next]), up);
        normalize_vector(&side);
        const f32 along = dot_product(side, apart);
        if (most < along) {
            best = side;
            most = along;
        }
    }
    return best;
}

/* The way a new velocity at the contact point turns the car. A hit from the
 * front or a short lever does not turn it. */
__attribute__((noinline, section(".recomp_patch")))
void find_hit_spin(s32 car, Flat point, f32 z, f32 x, s32 *spin) {
    if (body_mode(car) != 0) return;
    Flat lever = vector_difference(bodies[car].position, point);
    Flat direction;
    store_vector(bodies[car].velocity, &direction);
    normalize_vector(&direction);
    const f32 along = dot_product(direction, lever);
    const f32 frontal = along / vector_length(lever);
    build_vector(z, x, 0.0f, &direction);
    lever = cross_product(lever, direction);
    if (SHORTEST_LEVER < (f64)vector_length(lever) && (f64)frontal < FRONTAL) {
        normalize_vector(&lever);
        *spin = UPWARDS < (f64)lever.y ? 1 : -1;
    } else {
        *spin = 0;
    }
}

/* Velocities of two cars after a hit that gives back 0.3 of the speed. */
__attribute__((noinline, section(".recomp_patch")))
void solve_pair_velocities(s32 contact, f32 *first_z, f32 *first_x, f32 *second_z, f32 *second_x,
                   Flat first, Flat second) {
    const f32 first_mass = bodies[contacts[contact].first].mass;
    const f32 second_mass = bodies[contacts[contact].second].mass;
    const f32 total = first_mass + second_mass;
    f32 keeps = (f32)((f64)first_mass - (f64)second_mass * FIRST_BOUNCE);
    f32 takes = (f32)((f64)second_mass * FIRST_TAKES);
    *first_z = (first.z * keeps + second.z * takes) / total;
    *first_x = (first.x * keeps + second.x * takes) / total;
    keeps = (f32)((f64)second_mass - (f64)first_mass * SECOND_BOUNCE);
    takes = (f32)((f64)first_mass * SECOND_TAKES);
    *second_z = (first.z * takes + second.z * keeps) / total;
    *second_x = (first.x * takes + second.x * keeps) / total;
}

/* Velocity of a point on a car that turns about its middle. */
__attribute__((noinline, section(".recomp_patch")))
void turning_point_velocity(s32 car, Flat *velocity, f32 yaw, Flat point) {
    Flat lever = vector_difference(bodies[car].position, point);
    const f32 length = vector_length(lever);
    normalize_vector(&lever);
    const f32 speed = length * yaw;
    velocity->z = -speed * lever.x;
    velocity->x = speed * lever.z;
    velocity->y = 0.0f;
}

/* Splits a length along a heading; a very small part becomes 0. */
__attribute__((noinline, section(".recomp_patch")))
void split_along_heading(f32 heading, f32 length, f32 *z, f32 *x) {
    *z = cosine_of(heading) * length;
    if ((f64)absolute_value(*z) < SLOWEST_Z) *z = 0.0f;
    *x = sine_of(heading) * length;
    if ((f64)absolute_value(*x) < SLOWEST_X) *x = 0.0f;
}

/* Sets the velocity a car leaves the contact step with. */
__attribute__((noinline, section(".recomp_patch")))
void set_car_exit_velocity(s32 car, f32 z, f32 x) {
    bodies[car].push.z = z - bodies[car].velocity.z;
    bodies[car].push.x = x - bodies[car].velocity.x;
}

/* Moves a car some distance in a direction. */
__attribute__((noinline, section(".recomp_patch")))
void move_car_along(s32 car, Flat direction, f32 distance) {
    normalize_vector(&direction);
    bodies[car].position.z += direction.z * distance;
    bodies[car].position.x += direction.x * distance;
}
