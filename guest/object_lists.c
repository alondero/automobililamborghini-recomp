#include "object_lists.h"
#include "track_effects.h"

/* Recovered USA object pool handling. Each function is complete:
 *   reset_scene_pools  runtime 0x80010B10  empty every pool
 *   remove_object  runtime 0x80010EDC  free an object and its parts
 *   insert_part  runtime 0x8001227C  add one part to an object
 *   remove_part  runtime 0x800125A8  free one part of an object
 *   spawn_car  runtime 0x80012728  spawn a car, its reflection and shadow
 * Evidence and contracts: docs/race-helpers-source.md. */

#define REFLECTION_TEXTURE 0x8011f398u
#define SHADOW_TEXTURE 0x8013d3c8u

__attribute__((section(".recomp_patch")))
void reset_scene_pools(void) {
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

    for (counter = 0; counter < PUFFS; ++counter) {
        for (s32 list = 0; list < 3; ++list) {
            puffs(list)[counter].newer = (s16)(counter - 1);
            puffs(list)[counter].older = (s16)(counter + 1);
        }
    }
    counter = PUFFS - 1;
    for (s32 list = 0; list < 3; ++list) {
        free_links[list] = 0;
        used_links[list] = NONE;
        puffs(list)[PUFFS - 1].older = NONE;
    }
}

__attribute__((section(".recomp_patch")))
void remove_object(s32 index_argument) {
    const s16 index = (s16)index_argument;
    Vehicle *object = &vehicles[index];
    second_index = object->previous_object;
    row = object->next_object;
    scratch = (s16)object->flags;
    object->previous_object = free_object;
    object->next_object = NONE;
    free_object = index;
    if (row != NONE) vehicles[row].previous_object = second_index;
    else if (scratch & OBJECT_MOVING) moving_tail = second_index;
    else static_tail = second_index;
    if (second_index != NONE) vehicles[second_index].next_object = row;
    ++free_objects;

    part_index = (s16)object->first_part;
    while (part_index != NONE) {
        release_part();
        part_index = parts[part_index].next_part;
    }
    if (scratch & OBJECT_MATRICES) {
        block_index = object->matrix_block;
        next_block(block_index) = free_block;
        previous_block(free_block) = block_index;
        previous_block(block_index) = NONE;
        free_block = block_index;
        ++free_blocks;
    }
}

/* Returns 0, or -1 when no part is free. */
__attribute__((section(".recomp_patch")))
s32 insert_part(u32 mesh, s32 after_argument, s32 object, s32 flags, s32 unknown_0e, s32 unknown_10,
                  s32 unknown_12, s32 tilt_angle, s32 steer_angle, s32 roll_angle, s32 offset_x,
                  s32 height, s32 offset_z, s32 red, s32 green, s32 blue, s32 opacity) {
    const s16 after = (s16)after_argument;
    if (free_parts == 0) return NONE;
    link_part(after);
    Part *part = &parts[part_index];
    part->next_part = parts[after].next_part;
    parts[after].next_part = part_index;
    part->object = (s16)object;
    part->mesh = mesh;
    part->flags = (s16)flags;
    part->unknown_0e = (s16)unknown_0e;
    part->unknown_10 = (s16)unknown_10;
    part->unknown_12 = (s16)unknown_12;
    part->tilt_angle = (s16)tilt_angle;
    part->steer_angle = (s16)steer_angle;
    part->roll_angle = (s16)roll_angle;
    part->offset_x = (s16)offset_x;
    part->height = (s16)height;
    part->offset_z = (s16)offset_z;
    part->color[0] = (u8)red;
    part->color[1] = (u8)green;
    part->color[2] = (u8)blue;
    part->color[3] = (u8)opacity;
    return 0;
}

__attribute__((section(".recomp_patch")))
void remove_part(s32 after_argument) {
    const s16 after = (s16)after_argument;
    part_index = parts[after].next_part;
    if (part_index < 0) return;
    parts[after].next_part = parts[part_index].next_part;
    release_part();
}

/* Returns the car's object number. */
__attribute__((section(".recomp_patch")))
s32 spawn_car(u32 model, s32 flags, s32 category, u32 texture, u32 reflection_model, s32 parent,
                  f32 x, f32 y, f32 z, s32 rotation_x, s32 rotation_y, s32 rotation_z, f32 heading) {
    last_object = (s16)spawn_object(model, (s16)flags, 0, (s16)category, texture, (s16)parent,
                                  x, y, z, rotation_x, rotation_y, rotation_z);
    spawn_object(reflection_model, OBJECT_MOVING | OBJECT_AT_PARENT | OBJECT_REFLECTION, 0, (s16)category, REFLECTION_TEXTURE, last_object,
                  x, y, z, rotation_x, rotation_y, rotation_z);
    spawn_object(0, OBJECT_MATRICES | OBJECT_MOVING, 0, (s16)category, SHADOW_TEXTURE, last_object,
                  0.0f, 0.0f, 0.0f, rotation_x, rotation_y, rotation_z);
    vehicles[last_object].yaw_sin = 0.0f;
    vehicles[last_object].yaw_cos = 1.0f;
    vehicles[last_object].facing_x = sine_of(heading);
    vehicles[last_object].facing_z = cosine_of(heading);
    Vehicle *car = &vehicles[last_object];
    car->turns = PAIR_FACING;
    for (s32 wheel = 0; wheel < WHEELS; ++wheel) {
        car->suspension_travel[wheel] = 0;
        car->suspension_rate[wheel] = 0.0f;
        car->wheel_load[wheel] = 0x2000;
        car->wheel_rate[wheel] = 0;
    }
    car->unknown_e0 = 0;
    car->engine_speed = 0;
    car->steering_demand = 0;
    car->clutch = 0;
    car->gear = 0;
    car->brake_latch = 0;
    car->throttle_demand = 0;
    car->speed = 0;
    return last_object;
}
