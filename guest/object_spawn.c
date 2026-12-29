#include "object_lists.h"

/* Recovered USA object spawner, runtime 0x80011370..0x8001227C (ROM
 * 0x11F70..0x12E7C). Race setup and three small helpers call it on the game
 * thread. It takes a record from the free object list, links it into one of
 * two draw lists and to its parent, fills it, and allocates one part for each
 * entry of the model's part table.
 * Evidence and contracts: docs/object-spawn-source.md. */

#define spawned scratch_vehicle
#define entry second_index
#define last_part hits

static void link_object(s16 *tail) {
    if (*tail == NONE) {
        vehicles[spawned].next_object = NONE;
        vehicles[spawned].previous_object = NONE;
    } else {
        vehicles[spawned].previous_object = *tail;
        vehicles[*tail].next_object = spawned;
        vehicles[spawned].next_object = NONE;
    }
    *tail = spawned;
}

/* The new object goes at the end of its parent's chain. */
static void link_parent(s16 parent) {
    if (parent == NONE) return;
    if (vehicles[parent].linked_object != NONE) {
        second_index = vehicles[parent].linked_object;
        while (second_index != NONE) {
            parent = second_index;
            second_index = vehicles[parent].linked_object;
        }
    }
    vehicles[parent].linked_object = spawned;
}

static void take_matrix_block(void) {
    block_index = free_block;
    vehicles[spawned].matrix_block = block_index;
    free_block = next_block(block_index);
    counter = 0;
    row = MATRIX_ROWS;
    do {
        const MatrixRow source = default_rows[counter];
        *matrix_row(block_index, row) = source;
        *matrix_row(block_index, counter) = source;
        ++counter;
        ++row;
    } while (counter != MATRIX_ROWS);
    --free_blocks;
}

static void fill_part(const ModelPart *model) {
    Part *part = &parts[part_index];
    part->object = spawned;
    part->mesh = model->mesh;
    part->flags = model->flags;
    part->unknown_0e = model->unknown_08;
    part->unknown_10 = model->unknown_0a;
    part->unknown_12 = model->unknown_0c;
    part->tilt_angle = model->tilt_angle;
    part->steer_angle = model->steer_angle;
    part->roll_angle = model->roll_angle;
    part->offset_x = model->offset_x;
    part->height = model->height;
    part->offset_z = model->offset_z;
    for (s32 i = 0; i < 4; ++i) part->color[i] = model->color[i];
}

/* Returns the object, or -1 when the parts ran out and it was freed again. */
static s32 add_parts(const ModelPart *model) {
    for (entry = 0;; ++entry) {
        if (free_parts == 0) {
            if (entry == 0) vehicles[spawned].first_part = 0xffff;
            else parts[last_part].next_part = NONE;
            remove_object(spawned);
            return NONE;
        }
        link_part(spawned);
        if (entry == 0) vehicles[spawned].first_part = (u16)part_index;
        else parts[last_part].next_part = part_index;
        fill_part(&model[entry]);
        if (model[entry].more == NONE) {
            parts[part_index].next_part = NONE;
            return spawned;
        }
        last_part = part_index;
    }
}

__attribute__((section(".recomp_patch")))
s32 spawn_object(u32 model, s32 flags_argument, s32 channel, s32 category, u32 texture, s32 parent,
                  f32 x, f32 y, f32 z, s32 rotation_x, s32 rotation_y, s32 rotation_z) {
    const s16 flags = (s16)flags_argument;
    if (free_objects == 0) return NONE;
    spawned = free_object;
    free_object = vehicles[spawned].previous_object;
    link_object(flags & OBJECT_MOVING ? &moving_tail : &static_tail);
    --free_objects;

    Vehicle *vehicle = &vehicles[spawned];
    vehicle->flags = (u16)flags;
    vehicle->channel = (s16)channel;
    vehicle->category = (u16)category;
    vehicle->model = texture;
    vehicle->linked_object = NONE;
    vehicle->parent_object = (s16)parent;
    link_parent((s16)parent);
    vehicle->tilt_x = 0.0f;
    vehicle->ground_normal_neg_x = 0.0f;
    vehicle->tilt_cos = 1.0f;
    vehicle->tilt_y = 1.0f;
    vehicle->ground_normal_y = 1.0f;
    vehicle->tilt_sin = 0.0f;
    vehicle->tilt_z = 0.0f;
    vehicle->ground_normal_z = 0.0f;
    vehicle->position_x = x;
    vehicle->position_y = y;
    vehicle->position_z = z;
    vehicle->rotation_x = (s16)(rotation_x * 64);
    vehicle->rotation_y = (s16)(rotation_y * 64);
    vehicle->rotation_z = (s16)(rotation_z * 64);
    vehicle->turns = 0;
    vehicle->velocity_z = 0.0f;
    vehicle->velocity_y = 0.0f;
    vehicle->velocity_x = 0.0f;
    vehicle->light = player_count < 3 ? 0 : 2;
    vehicle->light_scale = 1.0f;
    if (flags & OBJECT_MATRICES) take_matrix_block();
    if (model == 0) {
        vehicle->first_part = 0xffff;
        return spawned;
    }
    return add_parts((const ModelPart *)model);
}
