#ifndef LAMBO_GUEST_OBJECT_LISTS_H
#define LAMBO_GUEST_OBJECT_LISTS_H

#include "race_world.h"

/* The scene's object, part and matrix-block pools. Each free list is linked
 * through "previous". Shared by guest/object_spawn.c and guest/object_lists.c.
 * Evidence and contracts: docs/race-helpers-source.md. */
#define OBJECT_MOVING 0x02      /* selects the second object list */
#define OBJECT_MATRICES 0x40    /* owns a block of 32 matrix rows */
#define NONE (-1)

/* The port's expanded race storage (docs/race-fields.md). The original pools
 * hold 30 objects, 60 parts and 12 matrix blocks. */
#define OBJECTS 64
#define PARTS 128
#define MATRIX_BLOCKS 32

#define static_tail S16_AT(0x800a5ee0u)
#define moving_tail S16_AT(0x800a5ee2u)
#define free_object S16_AT(0x800a6728u)
#define free_objects S16_AT(0x800a672au)
#define part_tail S16_AT(0x800a672cu)
#define free_part S16_AT(0x800a672eu)
#define free_parts S16_AT(0x800a6730u)

#define free_block S16_AT(0x800b9810u)
#define free_blocks S16_AT(0x800b9812u)
#define next_block(block) S16_AT(0x8091c004u + (u32)((s32)(block) * 8))
#define previous_block(block) S16_AT(0x8091c006u + (u32)((s32)(block) * 8))

/* Matrix blocks: 32 rows of four words, the second 16 rows a copy of the
 * first. */
#define MATRIX_ROWS 16
typedef struct {
    s32 word[4];
} MatrixRow;
#define default_rows ((MatrixRow *)U32_AT(0x800b9814u))
#define matrix_row(block, index) \
    ((MatrixRow *)(0x80920000u + (u32)((s32)(block) * 0x200 + (s32)(index) * 0x10)))

/* Takes a part from the free list into part_index. The original indexes the
 * part table with `owner`, not the new part, when the list is not empty, and
 * leaves the tail alone, so the list holds one useful entry. */
static inline void link_part(s16 owner) {
    part_index = free_part;
    free_part = parts[part_index].list_previous;
    if (part_tail == NONE) {
        parts[part_index].list_next = NONE;
        parts[part_index].list_previous = NONE;
        part_tail = part_index;
    } else {
        parts[owner].list_previous = part_tail;
        parts[part_tail].list_next = part_index;
        parts[owner].list_next = NONE;
    }
    --free_parts;
}

/* Returns part_index to the free list. */
static inline void release_part(void) {
    row = parts[part_index].list_next;
    D_800986F8 = parts[part_index].list_previous;
    parts[part_index].list_previous = free_part;
    parts[part_index].list_next = NONE;
    free_part = part_index;
    if (row == NONE) part_tail = D_800986F8;
    else parts[row].list_previous = D_800986F8;
    if (D_800986F8 != NONE) parts[D_800986F8].list_next = row;
    ++free_parts;
}

void func_80011ADC(s32 index);  /* free an object and its parts */
s32 func_80012E7C(u32 mesh, s32 after, s32 object, s32 field_0c, s32 field_0e, s32 field_10,
                  s32 field_12, s32 field_14, s32 steer_angle, s32 roll_angle, s32 field_1a,
                  s32 height, s32 field_1e, s32 red, s32 green, s32 blue, s32 opacity);
void func_800131A8(s32 after);  /* free the part linked after this one */

/* Channels from 13 are scenery, except in the port's larger race fields. */
#define CAR_IN_RACE 0x08
#define CAR_CHANNELS 13
static inline s32 is_car(s16 object) {
    const s16 channel = vehicles[object].channel;
    if (channel <= 0) return 0;
    if (channel < CAR_CHANNELS) return 1;
    return object >= 0 && object < OBJECTS && (vehicles[object].flags & CAR_IN_RACE);
}

#endif
