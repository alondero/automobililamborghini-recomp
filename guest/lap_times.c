#include "records.h"

/* Recovered USA lap completion, complete_lap, runtime 0x80029628..0x8002A294
 * (ROM 0x2A228..0x2AE94). handle_track_trigger (guest/track_triggers.c) calls it when
 * a car crosses the start line forwards. It counts the lap, then times it and
 * saves a lap record. Evidence: docs/race-helpers-source.md. */

#define LAST_COUNTED_LAP 32                 /* time trial laps wrap to 2 */
#define THIRD_SPLIT_VIEW 3
#define LAP_TIME_TICKS 180
#define NOTICE_UPDATES 60
#define SOUND_LAP_RECORD 21

#define racer (&racers[now_channel])

static void show(s32 player, s32 text) {
    notice[player + 1] = (s16)text;
    notice_ticks[player + 1] = NOTICE_UPDATES;
}

static void count_lap(s32 vehicle) {
    if (race_mode == MODE_TIME_TRIAL) {
        ++racer->lap;
        if (racer->lap >= LAST_COUNTED_LAP) racer->lap = 2;
    } else if (racer->lap <= lap_count + 1) {
        ++racer->lap;
        if (leader_lap < racer->lap && vehicles[vehicle].channel < FIRST_COMPUTER_CHANNEL)
            leader_lap = racer->lap;
    }
}

/* Stores the clock as the last lap and restarts it. Lap 1 starts at the first
 * crossing, so there is no time before lap 2. */
static s32 take_time(s32 player) {
    if (racer->lap < 2 || racer->lap > lap_count + 1) return 0;
    last_lap[player] = lap_clock[player];
    *lap_time(player, racer->lap - 2) = last_lap[player];
    lap_clock[player].part[TICKS] = 0;
    lap_clock[player].part[SECONDS] = 0;
    lap_clock[player].part[MINUTES] = 0;
    return 1;
}

static void save_record(s32 player) {
    if (lambo_lap_record() >= 0) return;
    LapRecords *const records =
        &(race_mode != MODE_TIME_TRIAL ? race_laps : trial_laps)[race_difficulty != 0];
    records->time[race_reversed][race_circuit] = best_lap;
    counter = 0;
    do {
        records->name[race_reversed][race_circuit][counter] = player_letter(player, counter);
        ++counter;
    } while (counter < NAME_LETTERS);
    save_needed = 1;
}

static void time_lap(s32 player) {
    s32 is_comparable;
    if (!take_time(player)) return;
    if (race_mode != MODE_ARCADE) notice_blocked[player] = LAP_TIME_TICKS;
    scratch_word = ticks(&last_lap[player]);
    is_comparable = lambo_lap_done(player, scratch_word);

    if (player_count < 3 && scratch_word < own_best_ticks[now_channel - 1]) {
        own_best_ticks[now_channel - 1] = scratch_word;
        own_best[now_channel - 1] = last_lap[player];
        if (vehicles[now_vehicle].channel < FIRST_COMPUTER_CHANNEL && racer->lap >= 3 &&
            race_mode != MODE_ARCADE)
            show(player, NOTICE_BEST_LAP);
    }
    if (!is_comparable || scratch_word >= best_lap_ticks) return;
    if (vehicles[now_vehicle].channel < FIRST_COMPUTER_CHANNEL && race_mode != MODE_ARCADE) {
        show(player, NOTICE_LAP_RECORD);
        play_sound(SOUND_LAP_RECORD, 0.5f, FULL_PITCH, CENTER_PAN, 0);
    }
    lambo_name_restore(player);
    best_lap_ticks = scratch_word;
    best_lap = last_lap[player];
    save_record(player);
}

__attribute__((section(".recomp_patch")))
void complete_lap(s32 vehicle_argument) {
    const s32 vehicle = (s16)vehicle_argument;
    ++racer->checkpoint_lap;
    if (racer->lap >= racer->checkpoint_lap) {
        /* A lap already counted, after driving back over the line. */
        if (racer->checkpoint_lap < racer->lap) racer->checkpoint_lap = racer->lap;
        return;
    }
    count_lap(vehicle);
    if (vehicles[vehicle].channel < FIRST_COMPUTER_CHANNEL && race_mode != MODE_DEMO)
        time_lap((s16)(vehicles[vehicle].channel - 1));
    else if (player_count == 3)
        take_time(THIRD_SPLIT_VIEW);        /* the computer car in the fourth view */
}
