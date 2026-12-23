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

#define SCREEN_BACK (-7)
#define SCREEN_RECORDS 7
#define SCREEN_NAME 13                      /* one for each player */
#define SCREEN_VICTORY 29
#define SCREEN_SAVE 31
#define PAGE_CHAMPIONSHIP_BESTS 16
#define BLINK_FRAMES 180
#define rumble_pack(port) S32_AT(0x80110f08u + (u32)((s32)(port) * 4))
#define first_place corner_a
#define second_place corner_b

void func_80050274(void);                   /* leave the results */
void lambo_name_save(void);                 /* host seam */

/* The Done button of name entry: the next player's name, then a warning when a
 * connected controller has no accessory, then back. */
__attribute__((section(".recomp_patch")))
void func_800400EC(void) {
    lambo_name_save();
    if (viewport < player_count) {
        ++viewport;
        change_screen(viewport + SCREEN_NAME);
        return;
    }
    counter = 0;
    do {
        if ((connected_ports & (1 << counter)) != 0 && rumble_pack(counter) == 0) {
            pak_message = SCREEN_SAVE;
            pak_search = 3;
            change_screen(SCREEN_SAVE);
            return;
        }
        ++counter;
    } while (counter < 4);
    change_screen(SCREEN_BACK);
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
    second_index = PLACES - 1;
    while (row >= counter) {
        third_index = 0;
        do {
            best->name[second_index][third_index] = best->name[row][third_index];
            ++third_index;
        } while (third_index < NAME_STRIDE);
        best->time[second_index] = best->time[row];
        --second_index;
        --row;
    }
    best->time[counter] = *total;
    row = 0;
    do {
        best->name[counter][row] = player_letter(player, row);
        ++row;
    } while (row < NAME_LETTERS);
    save_needed = 1;
    return counter;
}

static void show_records(void) {
    change_screen(SCREEN_RECORDS);
    record_page = (s16)(race_difficulty + PAGE_CHAMPIONSHIP_BESTS);
}

/* The Done button of the championship standings: the next round, or after the
 * last one the victory screen or the new records. */
__attribute__((section(".recomp_patch")))
void func_80041538(void) {
    shared_pads = 0;
    if (race_round < championship_rounds) {
        change_screen(SCREEN_BACK);
        return;
    }
    for (counter = 1; counter <= player_count; ++counter) {
        if (standing_place[counter] == 1) {
            victory_player = counter;
            change_screen(SCREEN_VICTORY);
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
