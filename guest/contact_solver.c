#include "car_bodies.h"

/* Recovered USA contact solver, solve_car_contacts, runtime 0x800601E4..0x80061C54
 * (ROM 0x60DE4..0x62854). solve_contacts calls it on the game thread when the
 * contacts of this update are known. It gives each car a new velocity and moves
 * the cars apart: two cars at a time, or a whole group of touching cars.
 * Evidence and contracts: docs/race-helpers-source.md. */

#define CONTACT_PAIR 2
#define CONTACT_GROUP 4
#define CONTACT_HELD_GROUP 5    /* one car of the group also has its own contact */
#define GROUP_LIMIT 24

#define FIRST_TURNS F64_AT(0x8008e760u)     /* 0.01 */
#define SECOND_TURNS F64_AT(0x8008e768u)    /* 0.01 */
#define DEEP_CONTACT F64_AT(0x8008e770u)    /* 0.8 */
#define FARTHEST F32_AT(0x8008e778u)        /* 10000000000 */
#define NEAREST F32_AT(0x8008e77cu)         /* 10000000000 */
#define GROUP_MOVES F64_AT(0x8008e780u)     /* 0.01 */
#define GROUP_SCALE F64_AT(0x8008e788u)     /* 0.08 */
#define GROUP_START F64_AT(0x8008e790u)     /* 150 */
#define MOVED_MARK F64_AT(0x8008e798u)      /* -10000000000 */
#define GROUP_STEP 150.0f
#define HELD_GROUP_STEP 80.0f
#define NEW_MARK (-1.0e10f)

/* A velocity in the ground plane. */
typedef struct {
    f32 z, x;
} Ground;

void build_vector(f32 z, f32 x, f32 y, Flat *result);          /* builds a vector */
void normalize_vector(Flat *vector);                               /* to length 1 */
f32 dot_product(Flat a, Flat b);                              /* dot product */
Flat cross_product(Flat a, Flat b);                             /* cross product */
void turning_point_velocity(s32 car, Flat *velocity, f32 yaw, Flat point);   /* velocity of a turning car at a point */
s32 cars_approach(s32 first, s32 second, s32 contact, f32 z, f32 x, s32 flag);  /* do they approach? */
void solve_pair_velocities(s32 contact, f32 *first_z, f32 *first_x, f32 *second_z, f32 *second_x,
                   Flat first, Flat second);                    /* velocities after the hit */
void split_along_heading(f32 heading, f32 length, f32 *z, f32 *x);
void start_hit_turn(s32 car, s32 contact, s32 turn, f32 z, f32 x);   /* turns a car */
void set_car_exit_velocity(s32 car, f32 z, f32 x);                      /* sets a car's new velocity */
void move_car_along(s32 car, Flat direction, f32 distance);      /* moves a car */
/* One system of linear equations gives the new velocities of a group. */
void find_holding_contact(s32 count, s32 *held_contact);
void fill_held_group_matrix(f32 *matrix, s32 *count);
void fill_held_group_values_z(f32 *matrix, f32 *values, s32 *count, s32 held_contact);     /* z */
void fill_held_group_values_x(f32 *matrix, f32 *values, s32 *count, s32 held_contact);     /* x */
void fill_group_matrix(f32 *matrix, s32 count);
void fill_group_values_z(f32 *matrix, f32 *values, s32 count);                        /* z */
void fill_group_values_x(f32 *matrix, f32 *values, s32 count);                        /* x */
void solve_equations(f32 *matrix, f32 *values, s32 count, f32 *result);
void keep_velocity_of_unparted_cars(s32 count, s32 contact_total, s32 *cars, f32 *z, f32 *x, s32 held_contact);

static f32 sqrt_inline(f32 value) {
    f32 root;
    __asm__("sqrt.s %0, %1" : "=f"(root) : "f"(value));
    return root;
}

/* Velocities after a hit between two cars. Returns whether it also turns them. */
static s32 pair_velocities(s32 index, Ground *first_new, Ground *second_new) {
    const s32 a = contacts[index].first, b = contacts[index].second;
    Flat first = bodies[a].velocity, second = bodies[b].velocity;
    Ground first_extra = {0.0f, 0.0f}, second_extra = {0.0f, 0.0f};
    s32 first_turns = 0, second_turns = 0;
    if (FIRST_TURNS < (f64)absolute_value(bodies[a].yaw)) {
        first_turns = 1;
        turning_point_velocity(a, &first, bodies[a].yaw, contacts[index].point);
    } else {
        build_vector(0.0f, 0.0f, 0.0f, &first);
    }
    if (SECOND_TURNS < (f64)absolute_value(bodies[b].yaw)) {
        second_turns = 1;
        turning_point_velocity(b, &second, bodies[b].yaw, contacts[index].point);
    } else {
        build_vector(0.0f, 0.0f, 0.0f, &second);
    }
    /* The original takes the second x speed from the first z speed here. */
    if (cars_approach(a, b, index, first.z - second.z, first.z - second.x, 1)) {
        solve_pair_velocities(index, &first_new->z, &first_new->x, &second_new->z, &second_new->x, first, second);
        if (first_turns) second_extra = *second_new;
        if (second_turns) first_extra = *first_new;
    }

    bodies[a].yaw = 0.0f;
    bodies[b].yaw = 0.0f;
    first = bodies[a].velocity;
    second = bodies[b].velocity;
    s32 hit = 1;
    if (cars_approach(a, b, index, first.z - second.z, first.x - second.x, 1)) {
        solve_pair_velocities(index, &first_new->z, &first_new->x, &second_new->z, &second_new->x, first, second);
    } else {
        /* They already part: the slower car takes the direction of the faster. */
        hit = 0;
        first_new->z = vector_length(first);
        second_new->z = vector_length(second);
        if (second_new->z < first_new->z) {
            *first_new = (Ground){first.z, first.x};
            split_along_heading(direction_angle(first.x, first.z), second_new->z, &second_new->z, &second_new->x);
        } else {
            *second_new = (Ground){second.z, second.x};
            split_along_heading(direction_angle(second.x, second.z), first_new->z, &first_new->z, &first_new->x);
        }
    }
    first_new->z += first_extra.z;
    first_new->x += first_extra.x;
    second_new->z += second_extra.z;
    second_new->x += second_extra.x;
    return hit;
}

/* How far the striker's corner is inside the other car. */
static f32 overlap(const Contact *contact, s32 other, Flat apart) {
    const Flat *const corner = bodies[other].corner;
    const f32 distance = vector_length(apart);
    const f32 along =
        dot_product(apart, vector_difference(bodies[contact->striker].position, contact->point));
    if (distance < bodies[contact->striker].radius && distance * distance < absolute_value(along))
        return (f32)((f64)bodies[contact->striker].radius * DEEP_CONTACT);

    /* The two corners of the other car nearest to the striker. */
    f32 second_best = FARTHEST, best = NEAREST;
    s32 second = -1, nearest = -1;
    for (s32 i = 0; i < WHEELS; ++i) {
        const f32 length = dot_product(apart, vector_difference(bodies[contact->striker].position, corner[i]));
        if (length < best) {
            second = nearest;
            second_best = best;
            nearest = i;
            best = length;
        } else if (length < second_best) {
            second = i;
            second_best = length;
        }
    }
    /* The corner on the other side of the nearest one, for the second edge. */
    Flat up;
    s32 beside;
    if ((second < nearest && second - nearest >= -1) || second - nearest >= 3) {
        build_vector(0.0f, 0.0f, 1.0f, &up);
        beside = nearest + 1;
        if (beside >= WHEELS) beside = 0;
    } else {
        build_vector(0.0f, 0.0f, -1.0f, &up);
        beside = nearest - 1;
        if (beside < 0) beside = WHEELS - 1;
    }
    Flat side = cross_product(vector_difference(corner[nearest], corner[beside]), up);
    Flat front = cross_product(vector_difference(corner[second], corner[nearest]), up);
    normalize_vector(&front);
    normalize_vector(&side);
    if (0.0f < dot_product(apart, side)) {
        side.z = -side.z;
        side.x = -side.x;
        side.y = -side.y;
    }
    const f32 front_edge = dot_product(corner[second], front);
    const f32 front_depth = front_edge - dot_product(contact->point, front);
    const f32 side_edge = dot_product(corner[nearest], side);
    const f32 side_depth = side_edge - dot_product(contact->point, side);
    const f32 side_size = absolute_value(side_depth);
    return side_size < absolute_value(front_depth) ? side_depth : front_depth;
}

static void solve_pair(s32 index) {
    const Contact *const contact = &contacts[index];
    Ground first, second;
    if (pair_velocities(index, &first, &second)) {
        start_hit_turn(contact->first, index, 1, first.z, first.x);
        start_hit_turn(contact->second, index, 1, second.z, second.x);
    }
    set_car_exit_velocity(contact->first, first.z, first.x);
    set_car_exit_velocity(contact->second, second.z, second.x);

    const s32 other = contact->striker == contact->first ? contact->second : contact->first;
    const Flat apart = vector_difference(bodies[contact->striker].position, bodies[other].position);
    const f32 depth = overlap(contact, other, apart);
    move_car_along(contact->striker, apart, -depth);
    move_car_along(other, apart, depth);
}

/* A group in which one car is held: every car also takes that car's shift. */
static void solve_held_group(s32 index) {
    f32 matrix[GROUP_LIMIT * GROUP_LIMIT];
    f32 z[GROUP_LIMIT], x[GROUP_LIMIT], values[GROUP_LIMIT];
    s32 count, held;
    list_group_cars(contacts[index].first, contact_count, 0, &count);
    find_holding_contact(count, &held);
    fill_held_group_matrix(matrix, &count);          /* adds one row to the system */
    fill_held_group_values_z(matrix, values, &count, held);
    solve_equations(matrix, values, count, z);
    fill_held_group_values_x(matrix, values, &count, held);
    solve_equations(matrix, values, count, x);
    --count;
    for (s32 i = 0; i < count; ++i) bodies[group[i]].field_bc = 0;
    if (count >= 3) keep_velocity_of_unparted_cars(count, contact_count, group, z, x, held);
    for (s32 i = 0; i < count; ++i) set_car_exit_velocity(group[i], z[i], x[i]);
    for (s32 i = 0; i < count; ++i) {
        bodies[group[i]].position.z += bodies[contacts[held].first].shift.z;
        bodies[group[i]].position.x += bodies[contacts[held].first].shift.x;
    }
    build_vector(0.0f, 0.0f, 0.0f, &bodies[contacts[held].first].shift);
    for (s32 i = 0; i < count; ++i) {
        Flat direction;
        build_vector(z[i], x[i], 0.0f, &direction);
        move_car_along(group[i], direction, HELD_GROUP_STEP);
    }
}

static void solve_group(s32 index) {
    f32 matrix[GROUP_LIMIT * GROUP_LIMIT];
    f32 z[GROUP_LIMIT], x[GROUP_LIMIT], values[GROUP_LIMIT], share[GROUP_LIMIT];
    s32 count;
    list_group_cars(contacts[index].first, contact_count, 0, &count);
    fill_group_matrix(matrix, count);
    fill_group_values_z(matrix, values, count);
    solve_equations(matrix, values, count, z);
    fill_group_values_x(matrix, values, count);
    solve_equations(matrix, values, count, x);
    for (s32 i = 0; i < count; ++i) bodies[group[i]].field_bc = 0;
    keep_velocity_of_unparted_cars(count, contact_count, group, z, x, -1);
    for (s32 i = 0; i < count; ++i) set_car_exit_velocity(group[i], z[i], x[i]);

    f32 most = -10.0f;
    for (s32 i = 0; i < count; ++i) {
        share[i] = x[i] * x[i] + z[i] * z[i];
        if (most < share[i]) most = share[i];
    }
    if (!(GROUP_MOVES < (f64)most)) return;
    for (s32 i = 0; i < count; ++i) share[i] /= most;
    /* The original compares here where a limit looks intended: the step is
     * either 0 or the whole limit. */
    const f32 step = GROUP_START < (f64)sqrt_inline(most) * GROUP_SCALE ? GROUP_STEP : 0.0f;
    for (s32 i = 0; i < count; ++i) {
        Body *const body = &bodies[group[i]];
        if ((f64)body->shift.y == MOVED_MARK) {
            build_vector(0.0f, 0.0f, 0.0f, &body->shift);
        } else {
            Flat direction;
            build_vector(z[i], x[i], 0.0f, &direction);
            move_car_along(group[i], direction, share[i] * step);
            build_vector(0.0f, 0.0f, NEW_MARK, &bodies[group[i]].shift);
        }
    }
}

__attribute__((section(".recomp_patch")))
void solve_car_contacts(void) {
    for (s32 i = 0; i < field_size; ++i) {
        bodies[i].field_bc = 0;
        if (bodies[i].turned == 0) build_vector(0.0f, 0.0f, 0.0f, &bodies[i].shift);
    }
    for (s32 i = 0; i < contact_count; ++i) {
        if (contacts[i].kind == CONTACT_PAIR) solve_pair(i);
        else if (contacts[i].kind == CONTACT_GROUP) solve_group(i);
        else if (contacts[i].kind == CONTACT_HELD_GROUP) solve_held_group(i);
    }
}
