#include "car_bodies.h"
#include "object_lists.h"

/* Recovered USA car-to-car contact step, func_800657CC, runtime 0x80064BCC..
 * 0x80066010 (ROM 0x657CC..0x66C10). The frame loop calls it once an update.
 * It copies every car into a body, lets func_8005E660 find and resolve the
 * contacts, plays one crash sound and copies the results back.
 * Evidence and contracts: docs/race-helpers-source.md. */

#define crash_delay S32_AT(0x8008c190u)
#define CRASH_DELAY 4
#define SOUND_CRASH 6

/* Wheel positions by model category: four across, then four along. */
#define wheel_x(category, wheel) F32_AT(0x8013e350u + (u32)((s32)(category) * 0x60 + (s32)(wheel) * 4))
#define wheel_z(category, wheel) F32_AT(0x8013e360u + (u32)((s32)(category) * 0x60 + (s32)(wheel) * 4))

/* The original keeps a second set of these four constants for a contact of
 * kind 1 or 2, with the same values. */
#define HEARING F64_AT(0x8008e890u)         /* 10000 */
#define HEARING_FULL F64_AT(0x8008e898u)    /* 10000 */
#define LOUDNESS F64_AT(0x8008e8a0u)        /* 24000 */
#define LOUDNESS_SCALE F64_AT(0x8008e8a8u)  /* 0.0001 */
#define QUIETEST 2048.0
#define RUMBLE_SCALE F64_AT(0x8008e8d0u)    /* 0.01 */
#define RUMBLE_START F64_AT(0x8008e8d8u)    /* 0.02 */
#define RUMBLE_LIMIT F64_AT(0x8008e8e0u)    /* 1.6 */
#define RUMBLE_FULL F32_AT(0x8008e8e8u)     /* 1.6 */
#define YAW_START F64_AT(0x8008e8f0u)       /* 0.01 */
#define YAW_LIMIT F64_AT(0x8008e8f8u)       /* 0.3926991 */
#define YAW_CAPPED F32_AT(0x8008e900u)      /* 0.1308997 */
#define YAW_SCALE F64_AT(0x8008e908u)       /* 0.33333333 */

f32 func_80065678(f32 size, f32 sign);      /* copies a sign */
void func_8005E660(void);                   /* find and resolve contacts */
void func_80066F84(s32 id, f32 pitch, s32 volume, s32 pan, s32 echo);

#define body (&bodies[counter])

static f32 square_root(f32 value) {
    f32 root;
    __asm__("sqrt.s %0, %1" : "=f"(root) : "f"(value));
    return root;
}

static void enter_car(s32 object) {
    const Vehicle *const vehicle = &vehicles[object];
    body->position.z = vehicle->position_z;
    body->position.x = vehicle->position_x;
    body->position.y = vehicle->position_y;
    body->velocity.z = vehicle->velocity_z;
    body->velocity.x = vehicle->velocity_x;
    body->velocity.y = 0.0f;
    body->heading = func_80064FA8(vehicle->facing_x, vehicle->facing_z);
    body->forwards = (f64)(vehicle->facing_x * body->velocity.x +
                           body->velocity.z * vehicle->facing_z) < 0.0 ? 0 : 1;
    if (body->turned == 0) body->yaw = func_80064FA8(-vehicle->yaw_sin, vehicle->yaw_cos);

    hits = (s16)vehicle->category;
    D_800986A8 = 0;
    do {
        local_x = wheel_x(hits, D_800986A8);
        local_y = 0.0f;
        local_z = wheel_z(hits, D_800986A8);
        func_80037780(object);
        body->corner[WHEELS - 1 - D_800986A8].z = vehicle->position_z + local_z;
        body->corner[WHEELS - 1 - D_800986A8].x = vehicle->position_x + local_x;
        body->corner[WHEELS - 1 - D_800986A8].y = 0.0f;
        ++D_800986A8;
    } while (D_800986A8 < WHEELS);
    body->mass = 1000.0f;
    body->field_98 = 0.0f;
    body->field_9c = 0.0f;
    body->field_a0 = 0.0f;
    body->radius = 300.0f;
}

/* Louder near the last body entered, which is the first car spawned: player
 * 1's. The balance follows the first camera. */
static void crash_sound(s32 index) {
    f32 level = func_8006424C(func_80063DF8(bodies[index].position, bodies[field_size - 1].position));
    if (!((f64)level < HEARING) || crash_delay != 0) return;
    level = (f32)((HEARING_FULL - (f64)level) * LOUDNESS * LOUDNESS_SCALE);
    if (!((f64)level > QUIETEST)) return;
    delta_x = bodies[index].position.x - camera_x[1];
    delta_z = bodies[index].position.z - camera_z[1];
    work = square_root(delta_x * delta_x + delta_z * delta_z);
    if (work != 0.0f)
        sine = (delta_z * camera_forward_x[1] - camera_forward_z[1] * delta_x) / work;
    else
        sine = 0.0f;
    func_80066F84(SOUND_CRASH, 0.5f, (s32)level, to_unsigned(64.0f * sine + 64.0f), 0);
    crash_delay = CRASH_DELAY;
}

static void rumble(void) {
    work = (f32)((f64)func_8006424C(body->push) * RUMBLE_SCALE);
    if (!((f64)work > RUMBLE_START)) return;
    if ((f64)work < 0.5) work = 0.5f;
    if ((f64)work > RUMBLE_LIMIT) work = RUMBLE_FULL;
    D_80098730 = (s16)(s32)(work * 60.0f);
    if (rumble_intensity(scratch) < D_80098730) {
        rumble_intensity(scratch) = D_80098730;
        rumble_ticks(scratch) = (f64)work < 2.0 ? 15 : 20;
    } else {
        rumble_ticks(scratch) = 10;
    }
}

static void leave_car(s32 object) {
    Vehicle *const vehicle = &vehicles[object];
    vehicle->position_x = body->position.x;
    vehicle->position_z = body->position.z;
    vehicle->velocity_x = vehicle->velocity_x + body->push.x;
    vehicle->velocity_z = vehicle->velocity_z + body->push.z;
    scratch = (s16)(vehicle->channel - 1);
    if (scratch < 4 && racers[scratch + 1].status != RACER_FINISHED) rumble();

    if (body->turned == 0 || !((f64)func_80064F64(body->yaw) > YAW_START)) return;
    if ((f64)func_80064F64(body->yaw) > YAW_LIMIT)
        body->yaw = func_80065678(YAW_CAPPED, body->yaw);
    else
        body->yaw = (f32)((f64)body->yaw * YAW_SCALE);
    vehicle->yaw_sin = -func_80075730(body->yaw);
    vehicle->yaw_cos = func_800758F0(body->yaw);
    body->turned = 0;
    body->yaw = 0.0f;
}

__attribute__((section(".recomp_patch")))
void func_800657CC(void) {
    counter = 0;
    for (s16 object = static_tail; object != NONE; object = vehicles[object].previous_object) {
        if (!is_car(object)) continue;
        enter_car(object);
        ++counter;
    }
    func_8005E660();

    s16 object = static_tail;
    counter = 0;
    for (s32 i = 0; i < BODIES; ++i) bodies[i].field_bc = 0;
    for (s32 i = 0; i < contact_count; ++i) {
        if (contacts[i].kind >= 3) {
            s32 unused;
            func_8005FABC(contacts[i].first, contact_count, 0, &unused);
            crash_sound(group[0]);
        } else if (contacts[i].kind != 0) {
            crash_sound(contacts[i].first);
        }
    }
    if (crash_delay != 0) --crash_delay;

    for (; object != NONE; object = vehicles[object].previous_object) {
        if (!is_car(object)) continue;
        leave_car(object);
        ++counter;
    }
}
