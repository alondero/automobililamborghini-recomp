#ifndef LAMBO_GUEST_RECORDS_H
#define LAMBO_GUEST_RECORDS_H

#include "race_world.h"

/* Saved record tables and driver names, shared by the lap, race and
 * menu sources. Evidence: docs/race-helpers-source.md. */

#define NAME_STRIDE 14
#define NAME_LETTERS 13
#define SECONDS_PER_MINUTE 60
#define TICKS_PER_SECOND 60
#define player_letter(player, letter) \
    U8_AT(0x800a4826u + (u32)((s32)(player) * NAME_LETTERS + (s32)(letter)))

/* Lap records of single races or time trials, by difficulty. */
#define DIRECTIONS 2
#define CIRCUITS 6
typedef struct {
    RaceTime time[DIRECTIONS][CIRCUITS];
    u8 name[DIRECTIONS][CIRCUITS][NAME_STRIDE];
} LapRecords;
_Static_assert(sizeof(LapRecords) == 0x108, "LapRecords stride");
#define race_laps ((LapRecords *)0x800a4172u)
#define trial_laps ((LapRecords *)0x800a4616u)

/* Best races, by table and difficulty: circuits 0 to 4, circuit 5, and
 * championships. */
#define PLACES 5
#define CHAMPIONSHIP_BESTS 2
typedef struct {
    RaceTime time[PLACES];
    u8 name[PLACES][NAME_STRIDE];
} BestRaces;
_Static_assert(sizeof(BestRaces) == 0x6e, "BestRaces stride");
#define best_races ((BestRaces (*)[2])0x800a4382u)

static inline s32 ticks(const RaceTime *time) {
    return (time->field[1] * SECONDS_PER_MINUTE + time->field[2]) * TICKS_PER_SECOND + time->field[3];
}

#endif
