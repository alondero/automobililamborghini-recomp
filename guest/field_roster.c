#include "race_world.h"

/* Recovered USA car draw for the computer drivers, func_8000637C, runtime
 * 0x8000577C..0x80005A24 (ROM 0x637C..0x6624). Race setup calls it.
 * Evidence and contracts: docs/race-helpers-source.md. */

#define CAR_TYPES 8
#define MODELS_OF_TYPE 3
#define DRAW_COLUMNS 16
#define type_taken S16S(0x800ce7d0u)
#define chosen_model S16S(0x800ce7e8u)      /* one entry per player */
#define model_type(model) S16_AT(0x8013d490u + (u32)((s32)(model) * 0x18))
/* The type each random column gives, one row per place in the field. */
#define type_draw(place, column) S16_AT(0x80088e98u + (u32)((s32)(place) * 0x20 + (column) * 2))
#define roster S16S(0x80901000u)            /* docs/race-fields.md */

s32 func_80075C30(void);                    /* random number */

__attribute__((section(".recomp_patch")))
void func_8000637C(void) {
    if (lambo_race_roster()) return;
    for (counter = 0; counter < CAR_TYPES; ++counter) type_taken[counter] = 0;
    for (counter = 0; counter < player_count; ++counter)
        ++type_taken[model_type(chosen_model[counter])];
    for (counter = player_count; counter < field_size; ++counter) {
        do {
            row = type_draw(counter, (func_80075C30() & 0x3c0) >> 6);
        } while (type_taken[row] != 0);
        ++type_taken[row];
        row = (s16)(row * MODELS_OF_TYPE);
        D_800986F8 = (s16)((func_80075C30() & 0x7c00) >> 10);
        D_800986F8 = D_800986F8 >= 22 ? 2 : D_800986F8 >= 11 ? 1 : 0;
        row = (s16)(row + D_800986F8);
        roster[counter] = row;
    }
}
