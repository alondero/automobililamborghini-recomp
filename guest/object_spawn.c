#include "object_lists.h"

/* Recovered USA object spawner, runtime 0x80011370..0x8001227C (ROM
 * 0x11F70..0x12E7C). Race setup and three small helpers call it on the game
 * thread. It takes a record from the free object list, links it into one of
 * two draw lists and to its parent, fills it, and allocates one part for each
 * entry of the model's part table.
 * Evidence and contracts: docs/object-spawn-source.md. */

/* One entry of a model's part table. */
typedef struct {
    s16 more;               /* -1 on the last entry */
    s16 field_02;
    u32 mesh;
    s16 field_08, field_0a, field_0c;
    s16 field_0e, field_10, field_12;
    s16 field_14, field_16, field_18;
    u8 field_1a[4];
    u8 unknown_1e[2];
} ModelPart;
_Static_assert(sizeof(ModelPart) == 0x20, "ModelPart stride");
_Static_assert(__builtin_offsetof(ModelPart, field_1a) == 0x1a, "field_1a");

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
    vehicles[spawned].field_0c = block_index;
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
    part->flags = model->field_02;
    part->field_0e = model->field_08;
    part->field_10 = model->field_0a;
    part->field_12 = model->field_0c;
    part->field_14 = model->field_0e;
    part->steer_angle = model->field_10;
    part->roll_angle = model->field_12;
    part->offset_x = model->field_14;
    part->height = model->field_16;
    part->offset_z = model->field_18;
    for (s32 i = 0; i < 4; ++i) part->color[i] = model->field_1a[i];
}

/* Returns the object, or -1 when the parts ran out and it was freed again. */
static s32 add_parts(const ModelPart *model) {
    for (entry = 0;; ++entry) {
        if (free_parts == 0) {
            if (entry == 0) vehicles[spawned].first_part = 0xffff;
            else parts[last_part].next_part = NONE;
            func_80011ADC(spawned);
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
s32 func_80011F70(u32 model, s32 flags_argument, s32 channel, s32 category, u32 texture, s32 parent,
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
    vehicle->field_20 = 0.0f;
    vehicle->tilt_cos = 1.0f;
    vehicle->tilt_y = 1.0f;
    vehicle->field_24 = 1.0f;
    vehicle->tilt_sin = 0.0f;
    vehicle->tilt_z = 0.0f;
    vehicle->field_28 = 0.0f;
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
