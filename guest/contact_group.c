#include "car_bodies.h"

/* Recovered USA equations for a group of touching cars, runtime
 * 0x8005E104..0x8005E2A0, 0x8005F348..0x8005F864, 0x800620FC..0x80062E60,
 * 0x80062EE8..0x80063158 and 0x80063694..0x80063D80. One system of linear
 * equations gives the new velocities on each axis: the first row keeps the
 * momentum, every other row sets the speed at which a car leaves the group's
 * first car. guest/contact_solver.c calls them. Evidence:
 * docs/contact-math-source.md. */

#define GROUP_LIMIT 24          /* floats in one matrix row */
typedef f32 Row[GROUP_LIMIT];

/* A body field that car_bodies.h does not name yet: the direction of the wall a
 * car touches. Nothing sets it, because the wall test is not in the game. */
#define wall_direction(car) (*(const Flat *)(bodies[car].unknown_ac + 4))
#define TURNED_BY_WALL 1
#define visited field_bc

#define HELD_MASS F32_AT(0x8008e7d0u)       /* 100000 */
#define HELD_BOUNCE_Z F64_AT(0x8008e7d8u)   /* 0.3, for each other car */
#define HELD_LAST_Z F64_AT(0x8008e7e0u)     /* 0.3, for the held one */
#define HELD_BOUNCE_X F64_AT(0x8008e7e8u)   /* 0.3 */
#define HELD_LAST_X F64_AT(0x8008e7f0u)     /* 0.3 */
#define BOUNCE_Z F64_AT(0x8008e7f8u)        /* 0.6 */
#define BOUNCE_X F64_AT(0x8008e800u)        /* 0.6 */
#define NO_CONTACT F32_AT(0x8008e808u)      /* 10000000000 */
#define SOLVABLE F64_AT(0x8008e828u)        /* 0.01 */
#define PIVOT F64_AT(0x8008e830u)           /* 0.0000000001 */
#define FACTOR F64_AT(0x8008e838u)          /* 0.0000000001 */
#define NEW_PIVOT F64_AT(0x8008e840u)       /* 0.01 */
#define NEW_FACTOR F64_AT(0x8008e848u)      /* 0.01 */

enum { AXIS_Z, AXIS_X };
#define axis_of(vector, axis) ((axis) == AXIS_Z ? (vector).z : (vector).x)

void build_vector(f32 z, f32 x, f32 y, Flat *result);
void normalize_vector(Flat *vector);           /* to length 1 */
f32 dot_product(Flat a, Flat b);          /* dot product */
Flat cross_product(Flat a, Flat b);         /* cross product */
s32 cars_approach(s32 first, s32 second, s32 contact, f32 z, f32 x, s32 pair);  /* do they approach? */
s32 place_in_group(s32 car, s32 count);
void mark_parting_cars(s32 index, s32 car, s32 contact_total, s32 count, f32 *z, f32 *x);
s32 walk_parting_cars(s32 index, s32 car, s32 contact_total, s32 count, f32 *z, f32 *x, s32 pair);
f32 matrix_determinant(Row *matrix, s32 count);

/* Cars that part from no other car of the group keep the velocity they had. */
__attribute__((noinline, section(".recomp_patch")))
void keep_velocity_of_unparted_cars(s32 count, s32 contact_total, s32 *cars, f32 *z, f32 *x, s32 held_contact) {
    for (s32 i = 0; i < count; ++i) mark_parting_cars(i, cars[i], contact_total, count, z, x);
    if (held_contact >= 0) bodies[contacts[held_contact].first].visited = 1;
    for (s32 i = 0; i < count; ++i) {
        const Body *const body = &bodies[cars[i]];
        if (body->visited) continue;
        z[i] = body->velocity.z;
        x[i] = body->velocity.x;
    }
}

/* Place of a car in the group. The original leaves the result unset for a car
 * outside it, which cannot be: the group holds every car they touch. */
__attribute__((noinline, section(".recomp_patch")))
s32 place_in_group(s32 car, s32 count) {
    for (s32 i = 0; i < count; ++i)
        if (group[i] == car) return i;
    return 0;
}

/* The original repeats the walk while its result is not 0, but it always is. */
__attribute__((noinline, section(".recomp_patch")))
void mark_parting_cars(s32 index, s32 car, s32 contact_total, s32 count, f32 *z, f32 *x) {
    walk_parting_cars(index, car, contact_total, count, z, x, 0);
}

/* Marks the cars that the new velocities part from this one, and the ones those
 * part from. Returns 0. */
__attribute__((noinline, section(".recomp_patch")))
s32 walk_parting_cars(s32 index, s32 car, s32 contact_total, s32 count, f32 *z, f32 *x, s32 pair) {
    for (s32 i = 0; i < contact_total; ++i) {
        const Contact *const contact = &contacts[i];
        for (s32 end = 0; end < 2; ++end) {
            const s32 self = end == 0 ? contact->first : contact->second;
            const s32 other = end == 0 ? contact->second : contact->first;
            if (self != car || bodies[other].visited) continue;
            const s32 place = place_in_group(other, count);
            if (cars_approach(car, other, i, z[index] - z[place], x[index] - x[place], pair)) continue;
            pair = 0;
            bodies[other].visited = 1;
            bodies[car].visited = 1;
            walk_parting_cars(place, other, contact_total, count, z, x, 0);
        }
    }
    return 0;
}

/* Every row but the first: this car's new speed minus the first car's. */
static void difference_rows(Row *matrix, s32 count) {
    for (s32 i = 1; i < count; ++i) {
        matrix[i][0] = -1.0f;
        for (s32 j = 1; j < count; ++j) matrix[i][j] = 0.0f;
        matrix[i][i] = 1.0f;
    }
}

/* System of a held group. The thing that holds the car joins as one more, very
 * heavy member, so the count grows by 1. */
__attribute__((noinline, section(".recomp_patch")))
void fill_held_group_matrix(Row *matrix, s32 *count) {
    s32 i;
    for (i = 0; i < *count; ++i) {
        bodies[group[i]].yaw = 0.0f;
        matrix[0][i] = bodies[group[i]].mass;
    }
    matrix[0][i] = HELD_MASS;
    ++*count;
    difference_rows(matrix, *count);
}

/* Right side of a held group's system for one axis. The holder's speed is the
 * part of the group's mean velocity along the held contact. */
static inline __attribute__((always_inline))
void held_values(Row *matrix, f32 *values, const s32 *count, s32 held_contact, s32 axis,
                 f64 bounce, f64 last_bounce) {
    const s32 cars = *count - 1;
    Flat mean;
    f32 mass = 0.0f;
    s32 i;
    values[0] = 0.0f;
    build_vector(0.0f, 0.0f, 0.0f, &mean);
    for (i = 0; i < cars; ++i) {
        const Body *const body = &bodies[group[i]];
        mean.z += body->mass * body->velocity.z;
        mean.x += body->mass * body->velocity.x;
        mass += body->mass;
    }
    mean.z /= mass;
    mean.x /= mass;
    Flat along = contacts[held_contact].point;
    const f32 dot = dot_product(mean, along);
    const f32 length = vector_length(along);
    normalize_vector(&along);
    const f32 held_speed = dot / length * axis_of(along, axis);

    for (i = 0; i < cars; ++i) values[0] += axis_of(bodies[group[i]].velocity, axis) * matrix[0][i];
    values[0] += matrix[0][i] * held_speed;
    const Body *const lead = &bodies[group[0]];
    for (i = 1; i < cars; ++i)
        values[i] = (f32)((f64)(axis_of(lead->velocity, axis) -
                                axis_of(bodies[group[i]].velocity, axis)) * bounce);
    values[i] = (f32)((f64)(axis_of(lead->velocity, axis) - held_speed) * last_bounce);
}

__attribute__((noinline, section(".recomp_patch")))
void fill_held_group_values_z(Row *matrix, f32 *values, s32 *count, s32 held_contact) {
    held_values(matrix, values, count, held_contact, AXIS_Z, HELD_BOUNCE_Z, HELD_LAST_Z);
}

__attribute__((noinline, section(".recomp_patch")))
void fill_held_group_values_x(Row *matrix, f32 *values, s32 *count, s32 held_contact) {
    held_values(matrix, values, count, held_contact, AXIS_X, HELD_BOUNCE_X, HELD_LAST_X);
}

/* System of a group without a held car. */
__attribute__((noinline, section(".recomp_patch")))
void fill_group_matrix(Row *matrix, s32 count) {
    for (s32 i = 0; i < count; ++i) matrix[0][i] = bodies[group[i]].mass;
    difference_rows(matrix, count);
}

/* Right side of that system on the z axis. It also ends every turn. */
__attribute__((noinline, section(".recomp_patch")))
void fill_group_values_z(Row *matrix, f32 *values, s32 count) {
    values[0] = 0.0f;
    for (s32 i = 0; i < count; ++i) {
        values[0] += bodies[group[i]].velocity.z * matrix[0][i];
        bodies[group[i]].yaw = 0.0f;
    }
    for (s32 i = 1; i < count; ++i)
        values[i] = (f32)((f64)(bodies[group[0]].velocity.z - bodies[group[i]].velocity.z) * BOUNCE_Z);
}

/* The same on the x axis. */
__attribute__((noinline, section(".recomp_patch")))
void fill_group_values_x(Row *matrix, f32 *values, s32 count) {
    values[0] = 0.0f;
    for (s32 i = 0; i < count; ++i) values[0] += bodies[group[i]].velocity.x * matrix[0][i];
    for (s32 i = 1; i < count; ++i)
        values[i] = (f32)((f64)(bodies[group[0]].velocity.x - bodies[group[i]].velocity.x) * BOUNCE_X);
}

/* The contact between a car and itself, which stands for a wall. */
static s32 wall_contact(s32 car) {
    if (bodies[car].turned != TURNED_BY_WALL) return -1;
    for (s32 i = 0; i < contact_count; ++i)
        if (contacts[i].first == car && contacts[i].second == car) return i;
    return -1;
}

/* Finds the wall contact that the group drives into hardest. The result stays
 * unset when there is none. */
__attribute__((noinline, section(".recomp_patch")))
void find_holding_contact(s32 count, s32 *held_contact) {
    f32 least = NO_CONTACT;
    for (s32 i = 0; i < count; ++i) {
        const s32 found = wall_contact(group[i]);
        if (found < 0) continue;
        const Flat side = cross_product(contacts[found].point, wall_direction(group[i]));
        const f32 speed = dot_product(bodies[group[i]].velocity, side);
        if (speed < least) {
            least = speed;
            *held_contact = found;
        }
    }
}

/* Solves the system with Cramer's rule. The result stays unset when the
 * determinant is almost 0. */
__attribute__((noinline, section(".recomp_patch")))
void solve_equations(Row *matrix, f32 *values, s32 count, f32 *result) {
    Row copy[GROUP_LIMIT];
    for (s32 i = 0; i < count; ++i)
        for (s32 j = 0; j < count; ++j) copy[i][j] = matrix[i][j];
    const f32 whole = matrix_determinant(copy, count);
    if (!(SOLVABLE <= (f64)absolute_value(whole))) return;
    for (s32 column = 0; column < count; ++column) {
        for (s32 i = 0; i < count; ++i)
            for (s32 j = 0; j < count; ++j) copy[i][j] = j == column ? values[i] : matrix[i][j];
        result[column] = matrix_determinant(copy, count) / whole;
    }
}

static void subtract_row(Row *matrix, s32 count, s32 to, s32 from, f32 factor) {
    for (s32 i = from; i < count; ++i) matrix[to][i] -= matrix[from][i] * factor;
}

/* Determinant. It clears the matrix below its diagonal on the way. */
__attribute__((noinline, section(".recomp_patch")))
f32 matrix_determinant(Row *matrix, s32 count) {
    s32 even = 1;       /* row swaps so far */
    for (s32 pivot = 0; pivot < count; ++pivot) {
        for (s32 below = pivot + 1; below < count; ++below) {
            f64 smallest = FACTOR;
            if (!(PIVOT < (f64)absolute_value(matrix[pivot][pivot]))) {
                s32 other = pivot + 1;
                while (other < count && !(NEW_PIVOT < (f64)absolute_value(matrix[other][pivot]))) ++other;
                if (other == count) return 0.0f;
                even = !even;
                for (s32 i = pivot; i < count; ++i) {
                    const f32 kept = matrix[pivot][i];
                    matrix[pivot][i] = matrix[other][i];
                    matrix[other][i] = kept;
                }
                smallest = NEW_FACTOR;
            }
            const f32 factor = matrix[below][pivot] / matrix[pivot][pivot];
            if (smallest < (f64)absolute_value(factor)) subtract_row(matrix, count, below, pivot, factor);
        }
    }
    f32 product = even ? 1.0f : -1.0f;
    for (s32 i = 0; i < count; ++i) product = matrix[i][i] * product;
    return product;
}
