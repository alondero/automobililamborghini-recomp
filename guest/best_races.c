#include "records.h"

/* Recovered USA name entry and best-race records: func_800400EC, runtime
 * 0x8003F4EC..0x8003F5F0 (ROM 0x400EC..0x401F0), func_800401F0,
 * 0x8003F5F0..0x8003FC58 (ROM 0x401F0..0x40858), and func_80041538,
 * 0x80040938..0x80040B7C (ROM 0x41538..0x4177C). The menu calls the first and
 * last through its item table. Evidence: docs/race-helpers-source.md. */

#define PLACES 5
typedef struct {
    RaceTime time[PLACES];
    u8 name[PLACES][NAME_STRIDE];
} BestRaces;
_Static_assert(sizeof(BestRaces) == 0x6e, "BestRaces stride");
#define championship_bests ((BestRaces *)0x800a453au)       /* by difficulty */
#define total_times ((const RaceTime *)0x80098e60u)         /* by player */

#define SCREEN_BACK (-7)
#define SCREEN_RECORDS 7
#define SCREEN_NAME 13                      /* one for each player */
#define SCREEN_VICTORY 29
#define SCREEN_SAVE 31
#define PAGE_CHAMPIONSHIP_BESTS 16
#define BLINK_FRAMES 180
#define connected_ports U8_AT(0x800a39d8u)
#define rumble_pack(port) S32_AT(0x80110f08u + (u32)((s32)(port) * 4))
#define rounds_in_championship S16_AT(0x800ce6b6u)
#define saved_result S16_AT(0x800ce6b8u)
#define standing_place S16S(0x80901300u)    /* by channel, docs/race-fields.md */
#define victory_player S16_AT(0x800985d0u)
#define record_page S16_AT(0x800985d8u)
#define record_blink S16S(0x800985e0u)
#define first_place S16_AT(0x800987a0u)
#define second_place S16_AT(0x800987e0u)

void func_800383A8(s32 screen);             /* change screen */
void func_80050274(void);                   /* leave the results */
void lambo_name_save(void);                 /* host seam */

/* The Done button of name entry: the next player's name, then a warning when a
 * connected controller has no accessory, then back. */
__attribute__((section(".recomp_patch")))
void func_800400EC(void) {
    lambo_name_save();
    if (viewport < player_count) {
        ++viewport;
        func_800383A8(viewport + SCREEN_NAME);
        return;
    }
    counter = 0;
    do {
        if ((connected_ports & (1 << counter)) != 0 && rumble_pack(counter) == 0) {
            S16_AT(0x800985f4u) = SCREEN_SAVE;
            S16_AT(0x800985f6u) = 3;
            func_800383A8(SCREEN_SAVE);
            return;
        }
        ++counter;
    } while (counter < 4);
    func_800383A8(SCREEN_BACK);
}

/* Enters one player's championship time in the best five. Returns the place
 * from 0, or -1 when the time is not good enough or the player did not finish. */
__attribute__((section(".recomp_patch")))
s32 func_800401F0(s32 player_argument) {
    const s32 player = (s16)player_argument;
    lambo_name_restore(player);
    const RaceTime *const total = &total_times[player];
    if (total->field[1] >= SECONDS_PER_MINUTE || total->field[1] < 0) return -1;
    scratch_word = ticks(total);

    BestRaces *const best = &championship_bests[race_difficulty != 0];
    counter = 0;
    do {
        if (scratch_word < ticks(&best->time[counter])) break;
        ++counter;
    } while (counter < PLACES);
    if (counter >= PLACES) return -1;

    row = PLACES - 2;
    D_800986F8 = PLACES - 1;
    while (row >= counter) {
        D_80098730 = 0;
        do {
            best->name[D_800986F8][D_80098730] = best->name[row][D_80098730];
            ++D_80098730;
        } while (D_80098730 < NAME_STRIDE);
        best->time[D_800986F8] = best->time[row];
        --D_800986F8;
        --row;
    }
    best->time[counter] = *total;
    row = 0;
    do {
        best->name[counter][row] = player_letter(player, row);
        ++row;
    } while (row < NAME_LETTERS);
    records_changed = 1;
    return counter;
}

static void show_records(void) {
    func_800383A8(SCREEN_RECORDS);
    record_page = (s16)(race_difficulty + PAGE_CHAMPIONSHIP_BESTS);
}

/* The Done button of the championship standings: the next round, or after the
 * last one the victory screen or the new records. */
__attribute__((section(".recomp_patch")))
void func_80041538(void) {
    S16_AT(0x800a3a28u) = 0;
    if (race_round < rounds_in_championship) {
        func_800383A8(SCREEN_BACK);
        return;
    }
    for (counter = 1; counter <= player_count; ++counter) {
        if (standing_place[counter] == 1) {
            victory_player = counter;
            func_800383A8(SCREEN_VICTORY);
            return;
        }
    }
    if (player_count < 2) {
        scratch = (s16)func_800401F0(0);
        if (scratch < 0 || saved_result != 0) {
            func_80050274();
            return;
        }
        show_records();
        record_blink[scratch] = BLINK_FRAMES;
        return;
    }
    /* A record by the first player skips the second player's time, and leaves
     * an old value in second_place for the test below. */
    first_place = (s16)func_800401F0(0);
    if (first_place < 0) second_place = (s16)func_800401F0(1);
    if ((first_place < 0 && second_place < 0) || saved_result != 0) {
        func_80050274();
        return;
    }
    show_records();
    if (first_place >= 0) record_blink[first_place] = BLINK_FRAMES;
    if (second_place >= 0) record_blink[second_place] = BLINK_FRAMES;
}
