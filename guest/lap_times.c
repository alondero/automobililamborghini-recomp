#include "records.h"

/* Recovered USA lap completion, func_8002A228, runtime 0x80029628..0x8002A294
 * (ROM 0x2A228..0x2AE94). func_8002AE94 (guest/track_triggers.c) calls it when
 * a car crosses the start line forwards. It counts the lap, then times it and
 * saves a lap record. Evidence: docs/race-helpers-source.md. */

#define LAST_COUNTED_LAP 32                 /* time trial laps wrap to 2 */
#define THIRD_SPLIT_VIEW 3
#define LAP_TIME_TICKS 180
#define NOTICE_UPDATES 60
#define NOTICE_LAP_RECORD 3
#define NOTICE_OWN_BEST 5
#define SOUND_LAP_RECORD 21
#define leader_lap S16_AT(0x80098732u)
/* Tables by player start at 0, tables by channel at 1. */
#define lap_clock ((RaceTime *)0x80098768u)
#define last_lap ((RaceTime *)0x800987a8u)
#define lap_shown S16S(0x800987e8u)
#define own_best ((RaceTime *)0x800987f8u)
#define own_best_ticks(channel) S32_AT(0x8009881cu + (u32)((s32)(channel) * 4))
#define lap_history(player, lap) \
    ((RaceTime *)(0x800988e8u + (u32)((s32)(player) * 0xf0 + (s32)(lap) * 8)))
#define best_lap (*(RaceTime *)0x80098838u)
#define best_lap_ticks S32_AT(0x80098844u)

/* Lap records, by direction and circuit. */
#define DIRECTIONS 2
#define CIRCUITS 6
typedef struct {
    RaceTime time[DIRECTIONS][CIRCUITS];
    u8 name[DIRECTIONS][CIRCUITS][NAME_STRIDE];
} LapRecords;
_Static_assert(sizeof(LapRecords) == 0x108, "LapRecords stride");
#define race_laps ((LapRecords *)0x800a4172u)       /* by difficulty */
#define trial_laps ((LapRecords *)0x800a4616u)

void func_80066F84(s32 id, f32 pitch, s32 volume, s32 pan, s32 echo);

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
    *lap_history(player, racer->lap - 2) = last_lap[player];
    lap_clock[player].field[3] = 0;
    lap_clock[player].field[2] = 0;
    lap_clock[player].field[1] = 0;
    return 1;
}

static void save_record(s32 player) {
    LapRecords *const records =
        &(race_mode != MODE_TIME_TRIAL ? race_laps : trial_laps)[race_difficulty != 0];
    records->time[race_reversed][race_circuit] = best_lap;
    counter = 0;
    do {
        records->name[race_reversed][race_circuit][counter] = player_letter(player, counter);
        ++counter;
    } while (counter < NAME_LETTERS);
    records_changed = 1;
}

static void time_lap(s32 player) {
    if (!take_time(player)) return;
    if (race_mode != MODE_ARCADE) lap_shown[player] = LAP_TIME_TICKS;
    scratch_word = ticks(&last_lap[player]);

    if (player_count < 3 && scratch_word < own_best_ticks(now_channel)) {
        own_best_ticks(now_channel) = scratch_word;
        own_best[now_channel - 1] = last_lap[player];
        if (vehicles[now_vehicle].channel < FIRST_COMPUTER_CHANNEL && racer->lap >= 3 &&
            race_mode != MODE_ARCADE)
            show(player, NOTICE_OWN_BEST);
    }
    if (scratch_word >= best_lap_ticks) return;
    if (vehicles[now_vehicle].channel < FIRST_COMPUTER_CHANNEL && race_mode != MODE_ARCADE) {
        show(player, NOTICE_LAP_RECORD);
        func_80066F84(SOUND_LAP_RECORD, 0.5f, FULL_PITCH, CENTER_PAN, 0);
    }
    lambo_name_restore(player);
    best_lap_ticks = scratch_word;
    best_lap = last_lap[player];
    save_record(player);
}

__attribute__((section(".recomp_patch")))
void func_8002A228(s32 vehicle_argument) {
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
