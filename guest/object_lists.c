#include "object_lists.h"

/* Recovered USA object pool handling. Each function is complete:
 *   func_80011710  runtime 0x80010B10  empty every pool
 *   func_80011ADC  runtime 0x80010EDC  free an object and its parts
 *   func_80012E7C  runtime 0x8001227C  add one part to an object
 *   func_800131A8  runtime 0x800125A8  free one part of an object
 *   func_80013328  runtime 0x80012728  spawn a car, its reflection and shadow
 * Evidence and contracts: docs/race-helpers-source.md. */

/* Three more lists of 30 records, 0x40 bytes each. */
#define LINKS 30
typedef struct {
    u8 unknown_00[2];
    s16 previous, next;
    u8 unknown_06[0x3a];
} Link;
_Static_assert(sizeof(Link) == 0x40, "Link stride");
#define link_table(list) ((Link *)0x800a4860u + (list) * LINKS)
#define link_free S16S(0x800b6738u)
#define link_used S16S(0x800b6748u)

#define last_car S16_AT(0x800b6782u)
#define REFLECTION_TEXTURE 0x8011f398u
#define SHADOW_TEXTURE 0x8013d3c8u

__attribute__((section(".recomp_patch")))
void func_80011710(void) {
    lambo_race_seam(RACE_SEAM_SCENE_RESET);
    moving_tail = NONE;
    static_tail = NONE;
    free_object = 0;
    free_objects = OBJECTS;
    for (counter = 0; counter != OBJECTS; ++counter) {
        vehicles[counter].next_object = (s16)(counter - 1);
        vehicles[counter].previous_object = (s16)(counter + 1);
    }
    vehicles[OBJECTS - 1].previous_object = NONE;

    part_tail = NONE;
    free_part = 0;
    free_parts = PARTS;
    for (counter = 0; counter != PARTS; ++counter) {
        parts[counter].object = NONE;
        parts[counter].list_next = (s16)(counter - 1);
        parts[counter].list_previous = (s16)(counter + 1);
    }
    parts[PARTS - 1].list_previous = NONE;

    free_block = 0;
    free_blocks = MATRIX_BLOCKS;
    for (counter = 0; counter != MATRIX_BLOCKS; ++counter) {
        previous_block(counter) = (s16)(counter - 1);
        next_block(counter) = (s16)(counter + 1);
    }
    next_block(MATRIX_BLOCKS - 1) = NONE;

    for (counter = 0; counter < LINKS; ++counter) {
        for (s32 list = 0; list < 3; ++list) {
            link_table(list)[counter].previous = (s16)(counter - 1);
            link_table(list)[counter].next = (s16)(counter + 1);
        }
    }
    counter = LINKS - 1;
    for (s32 list = 0; list < 3; ++list) {
        link_free[list] = 0;
        link_used[list] = NONE;
        link_table(list)[LINKS - 1].next = NONE;
    }
}

__attribute__((section(".recomp_patch")))
void func_80011ADC(s32 index_argument) {
    const s16 index = (s16)index_argument;
    Vehicle *object = &vehicles[index];
    D_800986F8 = object->previous_object;
    row = object->next_object;
    scratch = (s16)object->flags;
    object->previous_object = free_object;
    object->next_object = NONE;
    free_object = index;
    if (row != NONE) vehicles[row].previous_object = D_800986F8;
    else if (scratch & OBJECT_MOVING) moving_tail = D_800986F8;
    else static_tail = D_800986F8;
    if (D_800986F8 != NONE) vehicles[D_800986F8].next_object = row;
    ++free_objects;

    part_index = (s16)object->first_part;
    while (part_index != NONE) {
        release_part();
        part_index = parts[part_index].next_part;
    }
    if (scratch & OBJECT_MATRICES) {
        D_800986A8 = object->field_0c;
        next_block(D_800986A8) = free_block;
        previous_block(free_block) = D_800986A8;
        previous_block(D_800986A8) = NONE;
        free_block = D_800986A8;
        ++free_blocks;
    }
}

/* Returns 0, or -1 when no part is free. */
__attribute__((section(".recomp_patch")))
s32 func_80012E7C(u32 mesh, s32 after_argument, s32 object, s32 field_0c, s32 field_0e, s32 field_10,
                  s32 field_12, s32 field_14, s32 steer_angle, s32 roll_angle, s32 field_1a,
                  s32 height, s32 field_1e, s32 red, s32 green, s32 blue, s32 opacity) {
    const s16 after = (s16)after_argument;
    if (free_parts == 0) return NONE;
    link_part(after);
    Part *part = &parts[part_index];
    part->next_part = parts[after].next_part;
    parts[after].next_part = part_index;
    part->object = (s16)object;
    part->mesh = mesh;
    part->field_0c = (s16)field_0c;
    part->field_0e = (s16)field_0e;
    part->field_10 = (s16)field_10;
    part->field_12 = (s16)field_12;
    part->field_14 = (s16)field_14;
    part->steer_angle = (s16)steer_angle;
    part->roll_angle = (s16)roll_angle;
    part->field_1a = (s16)field_1a;
    part->height = (s16)height;
    part->field_1e = (s16)field_1e;
    part->field_20[0] = (u8)red;
    part->field_20[1] = (u8)green;
    part->field_20[2] = (u8)blue;
    part->field_20[3] = (u8)opacity;
    return 0;
}

__attribute__((section(".recomp_patch")))
void func_800131A8(s32 after_argument) {
    const s16 after = (s16)after_argument;
    part_index = parts[after].next_part;
    if (part_index < 0) return;
    parts[after].next_part = parts[part_index].next_part;
    release_part();
}

/* Returns the car's object number. */
__attribute__((section(".recomp_patch")))
s32 func_80013328(u32 model, s32 flags, s32 category, u32 texture, u32 reflection_model, s32 parent,
                  f32 x, f32 y, f32 z, s32 rotation_x, s32 rotation_y, s32 rotation_z, f32 heading) {
    last_car = (s16)func_80011F70(model, (s16)flags, 0, (s16)category, texture, (s16)parent,
                                  x, y, z, rotation_x, rotation_y, rotation_z);
    func_80011F70(reflection_model, 0x26, 0, (s16)category, REFLECTION_TEXTURE, last_car,
                  x, y, z, rotation_x, rotation_y, rotation_z);
    func_80011F70(0, OBJECT_MATRICES | OBJECT_MOVING, 0, (s16)category, SHADOW_TEXTURE, last_car,
                  0.0f, 0.0f, 0.0f, rotation_x, rotation_y, rotation_z);
    vehicles[last_car].yaw_sin = 0.0f;
    vehicles[last_car].yaw_cos = 1.0f;
    vehicles[last_car].facing_x = func_80075730(heading);
    vehicles[last_car].facing_z = func_800758F0(heading);
    Vehicle *car = &vehicles[last_car];
    car->field_10 = 0x10;
    for (s32 wheel = 0; wheel < WHEELS; ++wheel) {
        car->suspension_travel[wheel] = 0;
        car->suspension_push[wheel] = 0.0f;
        car->field_f0[wheel] = 0x2000;
        car->wheel_rate[wheel] = 0;
    }
    car->field_e0 = 0;
    car->engine_speed = 0;
    car->steering_demand = 0;
    car->clutch = 0;
    car->gear = 0;
    car->brake_latch = 0;
    car->throttle_demand = 0;
    car->speed = 0;
    return last_car;
}
