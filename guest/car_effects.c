#include "object_lists.h"

/* Recovered USA car effects, all on the game thread:
 *   func_80029DCC  runtime 0x800291CC  brake: add or brighten the brake part
 *   func_8002A070  runtime 0x80029470  brake released: fade and free it
 *   func_8002807C  runtime 0x8002747C  update every car's shadow
 *   func_80014D50  runtime 0x80014150  fit one shadow to the ground
 * Evidence and contracts: docs/race-helpers-source.md. */

#define LATCH_COUNT 0x7fff
#define LATCH_KEEP 0x8000
#define BRAKE_STEP 64
#define brake_mesh(category) U32_AT(0x8013d6d0u + (u32)(category) * 4)

#define SHADOW_CORNERS 15
#define SHADOW_LIFT 8.0f
#define shadow_shape ((MatrixRow *)0x8013d2d8u)
#define frame_buffer S16_AT(0x8008c184u)
#define light_x F32_AT(0x800a2fa8u)
#define light_z F32_AT(0x800a2facu)
#define light_along_x F32_AT(0x800a2fb0u)
#define light_along_z F32_AT(0x800a2fb4u)
#define SHADOW_STRETCH F64_AT(0x8008d920u)
#define half_of(row_pointer) ((s16 *)(row_pointer))

static void next_part_of(s32 steps) {
    part_index = (s16)vehicles[now_vehicle].first_part;
    while (steps--) part_index = parts[part_index].next_part;
}

__attribute__((section(".recomp_patch")))
void func_80029DCC(void) {
    if (vehicles[now_vehicle].brake_latch & LATCH_COUNT) {
        next_part_of(WHEELS);
        if (parts[part_index].field_20[3] < 255) parts[part_index].field_20[3] += BRAKE_STEP;
        return;
    }
    next_part_of(0);
    while (parts[part_index].next_part != NONE) part_index = parts[part_index].next_part;
    func_80012E7C(brake_mesh(vehicles[now_vehicle].category), part_index, now_vehicle, 11,
                  0, 0, 0, 0, 0, 0, 0, 0, NONE, 0, 0, 0, BRAKE_STEP - 1);
    ++vehicles[now_vehicle].brake_latch;
}

__attribute__((section(".recomp_patch")))
void func_8002A070(void) {
    if (!(vehicles[now_vehicle].brake_latch & LATCH_COUNT)) return;
    next_part_of(WHEELS - 1);
    hits = parts[part_index].next_part;
    parts[hits].field_20[3] -= BRAKE_STEP;
    if (parts[hits].field_20[3] < BRAKE_STEP) {
        func_800131A8(part_index);
        vehicles[now_vehicle].brake_latch &= (s16)LATCH_KEEP;
    }
    vehicles[now_vehicle].brake_demand = 0.0f;
}

__attribute__((section(".recomp_patch")))
void func_8002807C(void) {
    U32_AT(0x800b9814u) = (u32)shadow_shape;
    for (now_vehicle = static_tail; now_vehicle != NONE;
         now_vehicle = vehicles[now_vehicle].previous_object) {
        scratch = vehicles[now_vehicle].channel;
        if (!is_car(now_vehicle)) continue;
        now_channel = scratch < FIRST_COMPUTER_CHANNEL ? scratch : (s16)(scratch - 4);
        row = vehicles[vehicles[now_vehicle].linked_object].linked_object;
        D_800986A8 = vehicles[row].field_0c;
        func_80014D50(now_vehicle, D_800986A8);
    }
}

/* Turns each corner of the flat shape with the car, stretches it away from the
 * light, and sets its height from the ground. */
__attribute__((section(".recomp_patch")))
void func_80014D50(s32 vehicle_argument, s32 block_argument) {
    const s16 vehicle = (s16)vehicle_argument, block = (s16)block_argument;
    row = (s16)(frame_buffer * MATRIX_ROWS);
    counter = 0;
    do {
        local_x = (f32)half_of(&default_rows[counter])[0];
        local_y = 0.0f;
        local_z = (f32)half_of(&default_rows[counter])[2];
        func_80037780(vehicle);
        work = (local_x - light_x) * light_along_x + (local_z - light_z) * light_along_z;
        work = (f32)((f64)work * SHADOW_STRETCH);
        local_x += light_along_x * work;
        half_of(matrix_row(block, counter + row))[0] = (s16)(s32)local_x;
        local_z += light_along_z * work;
        half_of(matrix_row(block, counter + row))[2] = (s16)(s32)local_z;
        local_x += vehicles[vehicle].position_x;
        local_z += vehicles[vehicle].position_z;
        func_80014390();
        half_of(matrix_row(block, counter + row))[1] =
            (s16)(s32)(local_y - vehicles[vehicle].position_y + SHADOW_LIFT);
        ++counter;
    } while (counter < SHADOW_CORNERS);
}
