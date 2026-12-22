#include "race_world.h"

/* Recovered USA vehicle movement and ground contact, runtime
 * 0x800164C4..0x8001911C (ROM 0x170C4..0x19D1C). The engine update calls it on
 * the game thread with one vehicle index. It applies gravity and velocity,
 * turns the body toward the ground normal, runs wall collision, tests the four
 * wheels against the ground, and stands the car on the plane through three of
 * them.
 * Evidence and contracts: docs/vehicle-motion-source.md. */

/* One wheel. The original also uses two slots after the four wheels: slot 4
 * holds the body's up vector times 64, slot 5 a point on the ground plane. */
typedef struct {
    f32 x, y, z;
    u8 unknown_0c[0x0c];
    f32 ground;             /* height of the road, less suspension travel */
    f32 gap;                /* y above ground; zero or less touches */
} WheelPoint;
_Static_assert(sizeof(WheelPoint) == 0x20, "WheelPoint stride");
_Static_assert(__builtin_offsetof(WheelPoint, ground) == 0x18, "ground");
#define wheels ((WheelPoint *)0x800982c0u)
#define UP_VECTOR 4
#define BODY_POINT 5

/* Wheel centers by category: x for four wheels, then z. */
#define wheel_x(category, wheel) F32_AT(0x8013e310u + (u32)((s32)(category) * 0x60 + (s32)(wheel) * 4))
#define wheel_z(category, wheel) F32_AT(0x8013e320u + (u32)((s32)(category) * 0x60 + (s32)(wheel) * 4))

/* Last tire positions of the players, for tire marks and spray. */
typedef struct {
    f32 x, y, z;
} TirePoint;
#define tire_points ((TirePoint *)0x800bf0e0u)
#define tire_surfaces S16S(0x800bf1a0u)

/* Set by the ground query func_80014390: the triangle and its edge. */
#define ground_triangle U32_AT(0x800ce684u)
#define ground_surface S16_AT(0x800986a4u)
#define ground_material(block, surface) \
    S16_AT(U32_AT(0x800bf1d0u) + (u32)((s32)(block) * 64 + (s32)(surface) * 2 + 20))

/* ROM tables. A mask has one bit for each wheel. */
#define contact_bit S16S(0x80089090u)
#define plane_bit S16S(0x80089098u)
#define plane_first S16S(0x800890b0u)       /* the plane's wheels, by mask */
#define plane_pivot S16S(0x800890d0u)
#define plane_last S16S(0x800890f0u)

#define touching S16S(0x80098380u)          /* wheels on the ground, in order */
#define touching_count row
#define wheel D_800986A8
#define wheel_bit D_8009870A
#define first S16_AT(0x800987a0u)
#define pivot S16_AT(0x800987e0u)
#define last S16_AT(0x800987f0u)
#define opposite S16_AT(0x80098818u)

/* Scratch vectors, reused for several quantities in turn. */
#define old_height F32_AT(0x800ce680u)
#define normal_x tangent_x
#define normal_y F32_AT(0x80098ef8u)
#define normal_z tangent_z
#define edge_x F32_AT(0x8009b198u)
#define edge_y F32_AT(0x8009b1a8u)
#define edge_z F32_AT(0x8009b1d0u)
#define side_x F32_AT(0x8009b1d4u)
#define side_y F32_AT(0x8009b1d8u)
#define side_z F32_AT(0x8009b1dcu)
#define body_x F32_AT(0x8009b1e0u)
#define body_y F32_AT(0x800a2ba8u)
#define body_z F32_AT(0x800a2bacu)
#define pivot_x wall_x
#define pivot_y F32_AT(0x80098ca8u)
#define pivot_z wall_z
#define other_x F32_AT(0x800a2bc8u)
#define other_z F32_AT(0x800a2bd0u)
#define lean_x F32_AT(0x800a2bd4u)
#define lean_z F32_AT(0x800a2bdcu)

/* Constants stay at their ROM addresses, one for each use. */
#define UPRIGHT_LIMIT F64_AT(0x8008d940u)       /* 0.766 */
#define NORMAL_SMOOTHING F64_AT(0x8008d948u)    /* 0.3 */
#define SMALL_TURN F64_AT(0x8008d950u)          /* 0.99985 */
#define SMALL_TURN_COS F32_AT(0x8008d958u)      /* 0.99985 */
#define SLOPE_TURN F64_AT(0x8008d960u)          /* 1.4142 */
#define NO_TURN F64_AT(0x8008d968u)             /* 0.999999 */
#define LARGEST_TURN F64_AT(0x8008d970u)        /* 0.99939 */
#define LARGEST_TURN_SIN F32_AT(0x8008d978u)    /* 0.0349 */
#define LARGEST_TURN_COS F32_AT(0x8008d97cu)    /* 0.99939 */
#define SHORTEST_AXIS F64_AT(0x8008d980u)       /* 0.000000001 */

static void apply_velocity(Vehicle *vehicle) {
    delta_y = vehicle->velocity_y - 3.0f;
    if (delta_y < -151.0f) delta_y = -151.0f;
    if (151.0f < delta_y) delta_y = 151.0f;
    old_height = vehicle->position_y;
    vehicle->position_x = vehicle->position_x + vehicle->velocity_x;
    vehicle->position_y = vehicle->position_y + delta_y;
    vehicle->position_z = vehicle->position_z + vehicle->velocity_z;
}

/* Pitch and roll of the body whose up vector is near_x, near_y, near_z. */
static void set_pitch_and_roll(Vehicle *vehicle) {
    work = func_80075720(near_z * near_z + near_y * near_y);
    if ((f64)work != 0.0 && (f64)near_z != 0.0) {
        angle = 1.0f / work;
        vehicle->pitch_sin = near_z * angle;
        vehicle->pitch_cos = near_y * angle;
        side_y = work;
    } else {
        vehicle->pitch_sin = 0.0f;
        vehicle->pitch_cos = 1.0f;
        side_y = near_y;
    }
    work = func_80075720(near_x * near_x + side_y * side_y);
    if ((f64)work != 0.0 && (f64)near_x != 0.0) {
        work = 1.0f / work;
        vehicle->roll_sin = near_x * work;
        vehicle->roll_cos = side_y * work;
    } else {
        vehicle->roll_sin = 0.0f;
        vehicle->roll_cos = 1.0f;
    }
}

/* Continues the turn that the last contact chose, about the tilt axis. */
static void turn_body(Vehicle *vehicle) {
    WheelPoint *up = &wheels[UP_VECTOR];
    cosine = vehicle->tilt_cos;
    if ((f64)vehicle->tilt_cos == 1.0) {
        up->x = vehicle->field_20 * 64.0f;
        up->y = vehicle->field_24 * 64.0f;
        up->z = vehicle->field_28 * 64.0f;
        return;
    }
    sine = vehicle->tilt_sin;
    normal_x = vehicle->field_20;
    normal_y = vehicle->field_24;
    normal_z = vehicle->field_28;
    edge_x = vehicle->tilt_x;
    edge_y = vehicle->tilt_y;
    edge_z = vehicle->tilt_z;
    side_x = normal_y * edge_z - edge_y * normal_z;
    side_y = normal_z * edge_x - edge_z * normal_x;
    side_z = normal_x * edge_y - edge_x * normal_y;
    work = 1.0f / func_80075720(side_x * side_x + side_y * side_y + side_z * side_z);
    side_x = side_x * work;
    side_y = side_y * work;
    side_z = side_z * work;
    near_x = sine * side_x + cosine * normal_x;
    near_y = sine * side_y + cosine * normal_y;
    near_z = sine * side_z + cosine * normal_z;
    if ((f64)near_y <= UPRIGHT_LIMIT) {
        near_x = vehicle->field_20;
        near_y = vehicle->field_24;
        near_z = vehicle->field_28;
    }
    up->x = 64.0f * near_x;
    up->y = 64.0f * near_y;
    up->z = 64.0f * near_z;
    set_pitch_and_roll(vehicle);
}

/* A hard landing compresses the suspension. The stroke is limited to 12 units
 * either way, and a full stroke cancels the push. */
static void compress_suspension(Vehicle *vehicle) {
    work = -delta_y;
    if (48.0f < work) work = 48.0f;
    vehicle->suspension_push[wheel] = work;
    work_b = (f32)((f64)work_b + (f64)work * 0.25);
    if (12.0f <= work_b) {
        work_b = 12.0f;
        vehicle->suspension_push[wheel] = 0.0f;
    }
    if (work_b <= -12.0f) work_b = -12.0f;
    vehicle->suspension_travel[wheel] = (s16)(s32)(work_b * 512.0f);
    wheels[wheel].y = local_y - work_b;
}

static void place_wheel(s16 index) {
    WheelPoint *point = &wheels[wheel];
    local_x = wheel_x(hits, wheel);
    local_y = 0.0f;
    local_z = wheel_z(hits, wheel);
    func_80037780(index);
    local_x = local_x + body_x;
    point->x = local_x;
    local_y = local_y + body_y;
    point->y = local_y;
    local_z = local_z + body_z;
    point->z = local_z;
    point->y = point->y - 8.0f;
}

static void find_ground(const Vehicle *vehicle) {
    D_800986F8 = (s16)((now_channel - 1) * 4 + wheel);
    if (!(vehicle->channel < FIRST_COMPUTER_CHANNEL)) {
        func_80014390();
        return;
    }
    tire_points[D_800986F8].x = local_x;
    tire_points[D_800986F8].z = local_z;
    func_80014390();
    tire_points[D_800986F8].y = local_y;
    tire_surfaces[D_800986F8] = ground_surface;
}

static void test_wheel(s16 index) {
    Vehicle *vehicle = &vehicles[index];
    place_wheel(index);
    find_ground(vehicle);
    work_b = (f32)(vehicle->suspension_travel[wheel] >> 9);
    work = local_y - (wheels[wheel].y + work_b);
    delta_y = vehicle->fall_speed;
    if (0.0f <= work && delta_y < -40.0f) compress_suspension(vehicle);
    local_y = local_y - work_b;
    wheels[wheel].ground = local_y;
    pivot_y = wheels[wheel].y - local_y;
    wheels[wheel].gap = pivot_y;
    if (wheels[wheel].gap <= 0.0f) {
        touching[touching_count] = wheel;
        ++touching_count;
        vehicle->contact |= contact_bit[wheel];
    }
    D_80098730 = S16_AT(ground_triangle + 12);
    ground_surface = S16_AT(ground_triangle + 14);
    vehicle->wheel_surface[wheel] = ground_material(D_80098730, ground_surface);
}

static void stand_on_ground(s16 index) { wheels[index].y = wheels[index].ground; }

/* The wheel across the car moves by the same gap, but not below its ground. */
static s32 rock_wheel(s16 across, s16 lifted) {
    wheels[across].y = wheels[across].y + wheels[lifted].gap;
    if (!(wheels[across].y <= wheels[across].ground)) return 0;
    stand_on_ground(across);
    return 1;
}

static void choose_plane(s16 mask) {
    scratch = mask;
    first = plane_first[mask];
    pivot = plane_pivot[mask];
    last = plane_last[mask];
}

static void record_plane(Vehicle *vehicle) {
    vehicle->contact |= plane_bit[first];
    vehicle->contact |= plane_bit[pivot];
    vehicle->contact |= plane_bit[last];
}

static void one_wheel_down(Vehicle *vehicle) {
    pivot = touching[0];
    stand_on_ground(pivot);
    vehicle->contact |= plane_bit[pivot];
    opposite = pivot ^ 2;
    rock_wheel(opposite, pivot);
    first = (s16)(pivot - 1);
    if (first < 0) first = 3;
    last = (s16)(pivot + 1);
    if (last == WHEELS) last = 0;
}

/* Two wheels on one side or axle: the third plane point is midway between the
 * other two, one unit down. */
static void neighbours_down(Vehicle *vehicle) {
    WheelPoint *middle = &wheels[BODY_POINT];
    if ((vehicle->contact & 0xf) == 9) {
        first = 3;
        pivot = 0;
    }
    last = first ^ 2;
    if (rock_wheel(last, first)) choose_plane((contact_bit[last] | vehicle->contact) & 0xf);
    opposite = pivot ^ 2;
    if (rock_wheel(opposite, pivot)) choose_plane((contact_bit[opposite] | vehicle->contact) & 0xf);
    middle->x = (wheels[opposite].x - wheels[last].x) / 2.0f + wheels[last].x;
    middle->y = (wheels[opposite].y - wheels[last].y) / 2.0f + wheels[last].y - 1.0f;
    middle->z = (wheels[opposite].z - wheels[last].z) / 2.0f + wheels[last].z;
    last = BODY_POINT;
}

/* Two wheels on a diagonal: the car leans to the side its up vector is on. */
static void diagonal_down(Vehicle *vehicle) {
    last = pivot;
    pivot = (s16)(first + 1);
    normal_y = (wheels[first].y - wheels[last].y) / 2.0f;
    if (normal_y < 0.0f) wheels[pivot].y = wheels[pivot].y - normal_y;
    else wheels[pivot].y = wheels[pivot].y + normal_y;
    last = (s16)(first + 1);
    pivot_x = wheels[first].x;
    pivot_z = wheels[first].z;
    along_x = wheels[pivot].x - pivot_x;
    along_z = wheels[pivot].z - pivot_z;
    other_x = wheels[last].x - pivot_x;
    other_z = wheels[last].z - pivot_z;
    lean_x = wheels[UP_VECTOR].x;
    lean_z = wheels[UP_VECTOR].z;
    /* The original compares the side of the last wheel with the side of the up
     * vector. Both wheels are the same one, so the first side is always zero. */
    scratch = 0;
    if (0.0 <= (f64)(along_z * lean_x - along_x * lean_z)) ++scratch;
    if (scratch == 0) last ^= 2;
    choose_plane((vehicle->contact & 0xf) | contact_bit[last]);
}

/* Four wheels down: leave out the wheel that is lowest against the others. */
static void four_wheels_down(Vehicle *vehicle) {
    const f32 ground_0 = wheels[0].ground, ground_1 = wheels[1].ground;
    const f32 ground_2 = wheels[2].ground, ground_3 = wheels[3].ground;
    s16 *const high = touching;
    for (s32 i = 0; i < WHEELS; ++i) high[i] = 0;
    if (ground_3 + ground_1 - ground_0 < ground_2) ++high[0];
    if (ground_0 + ground_2 - ground_1 < ground_3) ++high[1];
    if (ground_1 + ground_3 - ground_2 < ground_0) ++high[2];
    if (ground_2 + ground_0 - ground_3 < ground_1) ++high[3];
    if (high[3] + high[1] < high[0] + high[2]) first = high[3] == 0 ? 2 : 0;
    else first = high[2] == 0 ? 1 : 3;
    pivot = (first + 1) & 3;
    last = (first + 2) & 3;
    stand_on_ground(first);
    stand_on_ground(pivot);
    stand_on_ground(last);
    vehicle->contact |= 0xf0;
}

static void fly(Vehicle *vehicle) {
    if ((f64)vehicle->tilt_cos != 1.0) {
        vehicle->field_20 = near_x;
        vehicle->field_24 = near_y;
        vehicle->field_28 = near_z;
    }
    vehicle->velocity_y = vehicle->position_y - old_height;
    vehicle->fall_speed = vehicle->velocity_y;
}

/* Sets the height on the plane through the three chosen points. Its normal is
 * left in normal_x, normal_y, normal_z. */
static void solve_plane(Vehicle *vehicle) {
    pivot_x = wheels[pivot].x;
    pivot_y = wheels[pivot].y;
    pivot_z = wheels[pivot].z;
    edge_x = wheels[first].x - pivot_x;
    edge_y = wheels[first].y - pivot_y;
    edge_z = wheels[first].z - pivot_z;
    side_x = wheels[last].x - pivot_x;
    side_y = wheels[last].y - pivot_y;
    side_z = wheels[last].z - pivot_z;
    normal_x = edge_y * side_z - side_y * edge_z;
    normal_y = edge_z * side_x - side_z * edge_x;
    normal_z = edge_x * side_y - side_x * edge_y;
    delta_x = pivot_x * normal_x + pivot_y * normal_y + pivot_z * normal_z;
    delta_y = vehicle->position_z * normal_z + vehicle->position_x * normal_x;
    vehicle->position_y = (delta_x - delta_y) / normal_y;
    vehicle->velocity_y = vehicle->position_y - old_height;
    vehicle->fall_speed = touching_count < 3 ? vehicle->velocity_y : 0.0f;
}

/* Chooses how far the body turns toward the new normal in the next update. */
static void set_tilt(Vehicle *vehicle) {
    work = 1.0f / func_80075720(normal_x * normal_x + normal_y * normal_y + normal_z * normal_z);
    normal_x = -normal_x * work;
    normal_y = normal_y * work;
    normal_z = normal_z * work;
    near_x = vehicle->field_20;
    near_y = vehicle->field_24;
    near_z = vehicle->field_28;
    vehicle->field_20 = normal_x;
    vehicle->field_24 = normal_y;
    vehicle->field_28 = normal_z;
    cosine = normal_x * near_x + normal_y * near_y + normal_z * near_z;
    cosine = (f32)((f64)cosine + (f64)(1.0f - cosine * cosine) * NORMAL_SMOOTHING);
    if ((f64)cosine < SMALL_TURN) cosine = SMALL_TURN_COS;
    if (normal_y < near_y) cosine = (f32)((f64)cosine * (1.0 - (f64)(1.0f - normal_y) * SLOPE_TURN));
    if (NO_TURN < (f64)cosine) {
        vehicle->tilt_cos = 1.0f;
        return;
    }
    if ((f64)cosine <= LARGEST_TURN) {
        vehicle->tilt_sin = LARGEST_TURN_SIN;
        vehicle->tilt_cos = LARGEST_TURN_COS;
    } else {
        vehicle->tilt_sin = func_80075720(1.0f - cosine * cosine);
        vehicle->tilt_cos = cosine;
    }
    edge_x = normal_y * near_z - near_y * normal_z;
    edge_y = normal_z * near_x - near_z * normal_x;
    edge_z = normal_x * near_y - near_x * normal_y;
    work = func_80075720(edge_x * edge_x + edge_y * edge_y + edge_z * edge_z);
    if (!(SHORTEST_AXIS < (f64)work)) return;
    work = 1.0f / work;
    vehicle->tilt_x = edge_x * work;
    vehicle->tilt_y = edge_y * work;
    vehicle->tilt_z = edge_z * work;
}

__attribute__((section(".recomp_patch")))
void func_800170C4(s32 index_argument) {
    const s16 index = (s16)index_argument;
    Vehicle *vehicle = &vehicles[index];
    apply_velocity(vehicle);
    turn_body(vehicle);
    func_8005AC84(index);

    vehicle->contact &= 0xf0;
    body_x = wheels[BODY_POINT].x = vehicle->position_x;
    body_y = wheels[BODY_POINT].y = vehicle->position_y;
    body_z = wheels[BODY_POINT].z = vehicle->position_z;
    hits = (s16)vehicle->category;
    touching_count = 0;
    wheel_bit = 1;
    for (wheel = 0; wheel != WHEELS; ++wheel) {
        test_wheel(index);
        wheel_bit = (s16)(wheel_bit * 2);
    }
    vehicle->contact &= 0xf;
    switch (touching_count) {
    case 1:
        one_wheel_down(vehicle);
        break;
    case 2:
        first = touching[0];
        pivot = touching[1];
        stand_on_ground(first);
        stand_on_ground(pivot);
        if ((first ^ pivot) & 1) neighbours_down(vehicle);
        else diagonal_down(vehicle);
        record_plane(vehicle);
        break;
    case 3:
        choose_plane(vehicle->contact & 0xf);
        stand_on_ground(first);
        stand_on_ground(pivot);
        stand_on_ground(last);
        record_plane(vehicle);
        break;
    case 4:
        four_wheels_down(vehicle);
        break;
    default:
        fly(vehicle);
        return;
    }
    solve_plane(vehicle);
    set_tilt(vehicle);
}
