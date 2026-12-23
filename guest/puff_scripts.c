#include "race_world.h"

/* Recovered USA puffs of smoke and spray. guest/smoke.c draws them.
 *   func_800139DC  runtime 0x80012DDC  starts a puff
 *   func_80013F88  runtime 0x80013388  frees a puff
 *   func_80031960  runtime 0x80030D60  updates the three lists, once an update
 *   func_80031998  runtime 0x80030D98  updates one list
 * A small script in ROM data changes the image and size of each puff.
 * Evidence and contracts: docs/track-geometry-source.md. */

#define NONE (-1)
#define LISTS 3

typedef struct {
    s16 script;
    s16 newer, older;       /* -1 ends the list; older also links free puffs */
    s16 position;           /* in the script, in words */
    s16 wait;               /* ticks between two script steps */
    s16 ticks;              /* left of the wait; -1 before the first step */
    u32 program;
    u8 unknown_10[2];
    s16 image;
    s32 field_14;
    u32 palette;
    s32 x, y, z;
    s32 drift[3];           /* units times 65536, for each tick */
    f32 scale[3];
} Puff;
_Static_assert(sizeof(Puff) == 0x40, "Puff stride");
_Static_assert(__builtin_offsetof(Puff, image) == 0x12, "Puff image");
_Static_assert(__builtin_offsetof(Puff, scale) == 0x34, "Puff scale");
#define puffs(list) ((Puff *)(0x800a4860u + (u32)((s32)(list) * 0x780)))
#define free_puff free_links                    /* by list, as is the next */
#define newest_puff used_links

#define puff_index scratch_vehicle
#define older_puff second_index
#define newer_puff row
#define script_now row
#define position_now counter
#define program_now U32_AT(0x800ce69cu)
#define programs ((const u32 *)0x80089714u)
#define FIXED_TO_FLOAT F64_AT(0x8008de50u)      /* about 1 / 65536 */
#define FIRST_WAIT 8

enum {
    PUFF_FREE = 0, PUFF_HOLD = 1, PUFF_WAIT = 2, PUFF_SCRIPT = 3, PUFF_JUMP = 4, PUFF_JUMP_TOO = 5,
    PUFF_SET_WAIT = 6, PUFF_SET_IMAGE = 7, PUFF_NEXT_IMAGE = 8, PUFF_MOVE = 11, PUFF_SET_SCALE = 15,
};

/* Takes a free puff, or the oldest one, and returns its index. */
__attribute__((noinline, section(".recomp_patch")))
s32 func_800139DC(s32 list_argument, s32 script, s32 field_14, s32 image, u32 palette,
                  s32 x, s32 y, s32 z, f32 scale_x, f32 scale_y, f32 scale_z) {
    const s16 list = (s16)list_argument;
    Puff *const all = puffs(list);
    puff_index = free_puff[list];
    if (puff_index >= 0) {
        free_puff[list] = all[puff_index].older;
        newer_puff = newest_puff[list];
        if (newer_puff >= 0) all[newer_puff].newer = puff_index;
        all[puff_index].older = newer_puff;
        all[puff_index].newer = NONE;
        newest_puff[list] = puff_index;
    } else {
        puff_index = newest_puff[list];
        while (all[puff_index].older != NONE) puff_index = all[puff_index].older;
        older_puff = all[puff_index].newer;
        all[older_puff].older = NONE;
        all[puff_index].newer = NONE;
        all[puff_index].older = newest_puff[list];
        older_puff = newest_puff[list];
        newest_puff[list] = puff_index;
        all[older_puff].newer = puff_index;
    }
    Puff *const puff = &all[puff_index];
    puff->script = (s16)script;
    puff->field_14 = field_14;
    puff->image = (s16)image;
    puff->palette = palette;
    puff->x = x;
    puff->y = y;
    puff->z = z;
    puff->scale[0] = scale_x;
    puff->scale[1] = scale_y;
    puff->scale[2] = scale_z;
    for (s32 axis = 0; axis < 3; ++axis) puff->drift[axis] = 0;
    puff->position = 0;
    puff->ticks = NONE;
    return puff_index;
}

__attribute__((noinline, section(".recomp_patch")))
void func_80013F88(s32 list_argument, s32 index_argument) {
    const s16 list = (s16)list_argument, index = (s16)index_argument;
    Puff *const all = puffs(list);
    older_puff = all[index].older;
    newer_puff = all[index].newer;
    all[index].older = free_puff[list];
    all[index].newer = NONE;
    free_puff[list] = index;
    if (newer_puff == NONE) newest_puff[list] = older_puff;
    else all[newer_puff].older = older_puff;
    if (older_puff != NONE) all[older_puff].newer = newer_puff;
}

static s32 next_word(void) {
    const s32 word = ((const s32 *)program_now)[position_now];
    ++position_now;
    return word;
}

/* Runs one script command. Returns nonzero when it ends the puff's step; then
 * puff_index is the next puff. */
static s32 run_command(s16 list) {
    const u32 command = (u32)next_word();
    Puff *const puff = &puffs(list)[puff_index];
    switch (command) {
    case PUFF_FREE:
        func_80013F88(list, puff_index);
        puff_index = older_puff;
        return 1;
    case PUFF_HOLD:
        puff->wait = NONE;
        puff_index = puff->older;
        return 1;
    case PUFF_WAIT:
        puff->position = position_now;
        puff_index = puff->older;
        return 1;
    case PUFF_SCRIPT:
        script_now = (s16)next_word();
        puff->program = programs[script_now];
        program_now = puff->program;
        puff->ticks = FIRST_WAIT;
        puff->wait = FIRST_WAIT;
        position_now = 0;
        break;
    case PUFF_JUMP:
    case PUFF_JUMP_TOO:
        position_now = (s16)next_word();
        break;
    case PUFF_SET_WAIT:
        puff->wait = (s16)next_word();
        puff->ticks = puff->wait;
        break;
    case PUFF_SET_IMAGE:
        puff->image = (s16)next_word();
        break;
    case PUFF_NEXT_IMAGE:
        ++puff->image;
        break;
    case PUFF_MOVE:
        puff->x += next_word();
        puff->y += next_word();
        puff->z += next_word();
        break;
    case PUFF_SET_SCALE:
        delta_x = (f32)((f64)(f32)next_word() * FIXED_TO_FLOAT);
        for (s32 axis = 0; axis < 3; ++axis) puff->scale[axis] = delta_x;
        break;
    }
    return 0;
}

/* The loop goes on with the same puff until its wait is over, so a wait passes
 * within one update. It only repeats the drift. */
__attribute__((noinline, section(".recomp_patch")))
void func_80031998(s32 list_argument) {
    const s16 list = (s16)list_argument;
    puff_index = newest_puff[list];
    while (puff_index != NONE) {
        Puff *const puff = &puffs(list)[puff_index];
        script_now = puff->script;
        if (script_now == NONE) for (;;) {}     /* the original never leaves either */
        if (puff->ticks == NONE) {
            puff->program = programs[script_now];
            program_now = puff->program;
            puff->position = 0;
            position_now = 0;
            puff->wait = FIRST_WAIT;
            puff->ticks = 1;
        } else {
            program_now = puff->program;
            position_now = puff->position;
        }
        puff->x += puff->drift[0] >> 16;
        puff->y += puff->drift[1] >> 16;
        puff->z += puff->drift[2] >> 16;
        --puff->ticks;
        if (puff->ticks != 0) continue;
        puff->ticks = puff->wait;
        while (!run_command(list)) {}
    }
}

__attribute__((noinline, section(".recomp_patch")))
void func_80031960(void) {
    for (s32 list = 0; list < LISTS; ++list) func_80031998(list);
}
