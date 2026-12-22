#ifndef LAMBO_GUEST_RECORDS_H
#define LAMBO_GUEST_RECORDS_H

#include "race_world.h"

/* Saved record tables and driver names, shared by guest/lap_times.c and
 * guest/best_races.c. Evidence: docs/race-helpers-source.md. */

#define NAME_STRIDE 14
#define NAME_LETTERS 13
#define SECONDS_PER_MINUTE 60
#define TICKS_PER_SECOND 60
#define player_letter(player, letter) \
    U8_AT(0x800a4826u + (u32)((s32)(player) * NAME_LETTERS + (s32)(letter)))
#define records_changed S16_AT(0x800a3a58u)

static inline s32 ticks(const RaceTime *time) {
    return (time->field[1] * SECONDS_PER_MINUTE + time->field[2]) * TICKS_PER_SECOND + time->field[3];
}

/* Host seam: puts the saved name back before a record copies it. */
void lambo_name_restore(s32 player);

#endif
