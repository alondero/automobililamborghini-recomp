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

void func_80064104(f32 z, f32 x, f32 y, Flat *result);
void func_80064150(Flat from, Flat *to);
void func_80064184(Flat *vector);           /* to length 1 */
f32 func_8006406C(Flat a, Flat b);          /* dot product */
Flat func_80063F3C(Flat a, Flat b);         /* cross product */
Flat func_8005F12C(s32 second, s32 first, s32 striker, Flat apart);
void func_8005F524(s32 car, Flat point, f32 z, f32 x, s32 *spin);

static f32 square_root(f32 value) {
    f32 root;
    __asm__("sqrt.s %0, %1" : "=f"(root) : "f"(value));
    return root;
}

/* Finds which way a hit turns a car; the turn itself starts at 0. */
__attribute__((noinline, section(".recomp_patch")))
void func_8005EBF4(s32 car, s32 contact, s32 turn, f32 z, f32 x) {
    if (SLOWEST_TURN < (f64)square_root(z * z + x * x) && turn != 0)
        func_8005F524(car, contacts[contact].point, z, x, &body_spin(car));
    bodies[car].yaw = 0.0f;
}

/* Do two cars with this relative speed approach? The loose test is for a pair,
 * the strict one, which also counts a speed of 0, for a group. */
__attribute__((noinline, section(".recomp_patch")))
s32 func_8005EEA0(s32 first, s32 second, s32 contact, f32 z, f32 x, s32 pair) {
    const Flat apart = func_80063DF8(bodies[second].position, bodies[first].position);
    Flat speed;
    func_80064104(z, x, 0.0f, &speed);
    const Flat side = func_8005F12C(second, first, contacts[contact].striker, apart);
    if (pair != 0)
        return (f64)func_8006406C(apart, speed) < 0.0 || (f64)func_8006406C(side, speed) < 0.0;
    return (f64)func_8006406C(side, speed) <= 0.0;
}

/* Outward direction of the hit side: of the car that was struck, the side that
 * points most along `apart`. */
__attribute__((noinline, section(".recomp_patch")))
Flat func_8005F12C(s32 second, s32 first, s32 striker, Flat apart) {
    const Flat *const corner = bodies[striker != second ? second : first].corner;
    Flat up, best = {0.0f, 0.0f, 0.0f};
    f32 most = NO_SIDE;
    func_80064104(0.0f, 0.0f, 1.0f, &up);
    for (s32 i = 0; i < WHEELS; ++i) {
        const s32 next = i != WHEELS - 1 ? i + 1 : 0;
        Flat side = func_80063F3C(func_80063DF8(corner[i], corner[next]), up);
        func_80064184(&side);
        const f32 along = func_8006406C(side, apart);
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
void func_8005F524(s32 car, Flat point, f32 z, f32 x, s32 *spin) {
    if (body_mode(car) != 0) return;
    Flat lever = func_80063DF8(bodies[car].position, point);
    Flat direction;
    func_80064150(bodies[car].velocity, &direction);
    func_80064184(&direction);
    const f32 along = func_8006406C(direction, lever);
    const f32 frontal = along / func_8006424C(lever);
    func_80064104(z, x, 0.0f, &direction);
    lever = func_80063F3C(lever, direction);
    if (SHORTEST_LEVER < (f64)func_8006424C(lever) && (f64)frontal < FRONTAL) {
        func_80064184(&lever);
        *spin = UPWARDS < (f64)lever.y ? 1 : -1;
    } else {
        *spin = 0;
    }
}

/* Velocities of two cars after a hit that gives back 0.3 of the speed. */
__attribute__((noinline, section(".recomp_patch")))
void func_80062854(s32 contact, f32 *first_z, f32 *first_x, f32 *second_z, f32 *second_x,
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
void func_80062B04(s32 car, Flat *velocity, f32 yaw, Flat point) {
    Flat lever = func_80063DF8(bodies[car].position, point);
    const f32 length = func_8006424C(lever);
    func_80064184(&lever);
    const f32 speed = length * yaw;
    velocity->z = -speed * lever.x;
    velocity->x = speed * lever.z;
    velocity->y = 0.0f;
}

/* Splits a length along a heading; a very small part becomes 0. */
__attribute__((noinline, section(".recomp_patch")))
void func_80062C34(f32 heading, f32 length, f32 *z, f32 *x) {
    *z = func_800758F0(heading) * length;
    if ((f64)func_80064F64(*z) < SLOWEST_Z) *z = 0.0f;
    *x = func_80075730(heading) * length;
    if ((f64)func_80064F64(*x) < SLOWEST_X) *x = 0.0f;
}

/* Sets the velocity a car leaves the contact step with. */
__attribute__((noinline, section(".recomp_patch")))
void func_80063A60(s32 car, f32 z, f32 x) {
    bodies[car].push.z = z - bodies[car].velocity.z;
    bodies[car].push.x = x - bodies[car].velocity.x;
}

/* Moves a car some distance in a direction. */
__attribute__((noinline, section(".recomp_patch")))
void func_80063D58(s32 car, Flat direction, f32 distance) {
    func_80064184(&direction);
    bodies[car].position.z += direction.z * distance;
    bodies[car].position.x += direction.x * distance;
}
