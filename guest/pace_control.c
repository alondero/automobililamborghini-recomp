#include "race_world.h"

/* Recovered USA catch-up control, runtime 0x80008558..0x80009920 (ROM
 * 0x9158..0xA520). The race frame calls it once an update on the game thread.
 * It measures how far every car has come, chooses a target pace for each from
 * its gap to the leader, and turns the pace into tire grip and gearing.
 * Evidence and contracts: docs/pace-control-source.md. */

#define PHASE_RACING 3
#define catch_up_setting S16_AT(0x800ce7b4u)
#define field_strength index_b                  /* raises the gap a car may keep */
#define computer_pace S16_AT(0x8009873au)

/* USA tables: nine gaps for ranks 0..8, and two rows of nine pace limits for
 * grid ranks 0..8. A larger field reuses the last entry. */
#define PACE_ENTRIES 9
static inline s32 pace_entry(s16 rank) { return rank < PACE_ENTRIES ? rank : PACE_ENTRIES - 1; }
#define rank_gap(rank) F32_AT(0x80088f58u + (u32)(pace_entry(rank) * 4))
#define pace_limit(difficulty, rank) \
    F32_AT(0x80088f7cu + (u32)((s32)(difficulty) * 36 + pace_entry(rank) * 4))

/* Constants stay at their ROM addresses, one for each use. */
#define EASY_SLOWDOWN F64_AT(0x8008d7c0u)       /* 0.1 */
#define FAR_STEP F32_AT(0x8008d7c8u)            /* 0.02 */
#define GAP_PACE F64_AT(0x8008d7d0u)            /* 0.2 */
#define GAP_PACE_BASE F64_AT(0x8008d7d8u)       /* 101 */
#define NEAR_STEP F32_AT(0x8008d7e0u)           /* 0.04 */
#define CLOSE_STEP F32_AT(0x8008d7e4u)          /* -0.002 */
#define LEADER_STEP F32_AT(0x8008d7e8u)         /* -0.02 */
#define RECOVER_STEP F32_AT(0x8008d7ecu)        /* 0.1 */
#define SETTLE_STEP F32_AT(0x8008d7f0u)         /* -0.025 */
#define STRENGTH_GAP F64_AT(0x8008d7f8u)        /* 0.1 */
#define CHASE_MARGIN F64_AT(0x8008d800u)        /* 0.4 */
#define CHASE_STEP F64_AT(0x8008d808u)          /* 0.01 */
#define CHASE_STEP_BASE F64_AT(0x8008d810u)     /* 0.001 */
#define LOST_STEP F32_AT(0x8008d818u)           /* 0.05 */
#define GAP_TARGET F64_AT(0x8008d820u)          /* 2.7 */
#define GAP_STEP F64_AT(0x8008d828u)            /* 0.03 */
#define GAP_STEP_BASE F64_AT(0x8008d830u)       /* 0.0025 */
#define HOLD_STEP F32_AT(0x8008d838u)           /* -0.06 */
#define RATIO_ABOVE F64_AT(0x8008d840u)         /* 0.01 */
#define GRIP_ABOVE F64_AT(0x8008d848u)          /* 0.00012 */
#define RATIO_BELOW F64_AT(0x8008d850u)         /* 0.0015 */
#define RATIO_BELOW_BASE F64_AT(0x8008d858u)    /* 1.01 */

static void set_target(Racer *racer, f32 target, f32 step) {
    racer->pace_target = target;
    racer->pace_step = step;
}

/* On the easy level a lone player more than a third of a lap behind slows the
 * cars that are close to the leader. The original stops one channel short. */
static void slow_rivals(const Racer *racer) {
    if (race_difficulty != 0 || player_count != 1) return;
    if (!(35.0f < racers[leader_channel].progress - racer->progress)) return;
    for (counter = 1; counter < field_size; ++counter) {
        if (racer->pit_view != 0) continue;
        work = 1.0f + racers[leader_channel].progress - racers[counter].progress;
        if (!(work <= 35.0f)) continue;
        work = (f32)((f64)(35.0f / work) * EASY_SLOWDOWN + 4.0);
        racers[counter].field_2e -= (s16)(s32)work;
    }
}

static void pace_player(Racer *racer) {
    slow_rivals(racer);
    if (catch_up_setting == 0 || player_count < 2) {
        set_target(racer, 100.0f, racer->pace < 100.0f ? RECOVER_STEP : SETTLE_STEP);
        return;
    }
    if (racer->rank < 2) {
        if (100.0f < racer->pace) set_target(racer, 100.0f, LEADER_STEP);
        return;
    }
    reach = racers[leader_channel].progress - racer->progress;
    if (25.0f < reach) {
        set_target(racer, 100.0f <= reach ? 109.0f : 106.0f, FAR_STEP);
    } else if (3.0f <= reach) {
        set_target(racer, (f32)((f64)reach * GAP_PACE + GAP_PACE_BASE), NEAR_STEP);
    } else if (100.0f < racer->pace_target) {
        set_target(racer, 100.0f, CLOSE_STEP);
    }
}

/* A computer car behind its grid place chases the car now holding it. */
static void chase_grid_place(Racer *racer, f32 base) {
    for (viewport_port = 1; viewport_port <= field_size; ++viewport_port)
        if (racers[viewport_port].rank == second_index) break;
    reach = racers[viewport_port].progress - racer->progress;
    if (racer->pit_view == 0) racer->field_2e += 2;
    reach = (f32)((f64)reach - CHASE_MARGIN);
    if (0.0 < (f64)reach) {
        if (3.0 < (f64)reach) reach = 3.0f;
        const f32 limit = pace_limit(race_difficulty, second_index);
        racer->pace_target = base + 5.0f + reach * 7.0f;
        if (limit < racer->pace_target) racer->pace_target = limit;
        racer->pace_step = (f32)((f64)reach * CHASE_STEP + CHASE_STEP_BASE);
    }
    if (race_difficulty != 0 && player_count == 1 && leader_channel == now_channel && racer->pit_view == 0)
        racer->field_2e += 2;
}

/* Further behind the leader than the car's rank allows. */
static void close_gap(Racer *racer, f32 base) {
    reach = reach - work;
    if (!(0.0f < reach)) return;
    if (4.0f < reach && racer->pit_view == 0) racer->field_2e += 4;
    if (10.0f < reach && racer->pit_view == 0) {
        racer->field_2e += 2;
        set_target(racer, 102.0f, LOST_STEP);
        return;
    }
    set_target(racer, (f32)((f64)base + (f64)reach * GAP_TARGET),
               (f32)((f64)reach * GAP_STEP + GAP_STEP_BASE));
}

static void pace_computer(Racer *racer, f32 base) {
    reach = racer->progress;
    if (reach < 140.0f && race_mode != MODE_DEMO) {
        /* Early in the race the pace follows the grid alone. */
        racer->pace_target = (f32)((field_size - racer->grid_rank) * 4 + 95);
        racer->pace = racer->pace_target;
        racer->pace_step = 0.0f;
        return;
    }
    third_index = racer->rank;
    second_index = racer->grid_rank;
    reach = racers[leader_channel].progress - reach;
    work = (f32)((f64)(f32)field_strength * STRENGTH_GAP + 1.0);
    if (1.5 < (f64)work) work = 1.5f;
    work = work * rank_gap(third_index);
    if (second_index < third_index) {
        chase_grid_place(racer, base);
    } else if (work + 1.0f < reach) {
        close_gap(racer, base);
    } else {
        set_target(racer, base, HOLD_STEP);
        if (racer->pit_view == 0) racer->field_2e -= reach <= work ? 3 : 1;
    }
}

/* Moves the pace toward its target and derives grip and gearing from it. */
static void apply_pace(Racer *racer) {
    racer->pace = racer->pace + racer->pace_step;
    if (0.0f < racer->pace_step) {
        if (racer->pace_target < racer->pace) racer->pace = racer->pace_target;
    } else {
        if (racer->pace < racer->pace_target) racer->pace = racer->pace_target;
    }
    if ((f32)racer->pace_whole < racer->pace) ++racer->pace_whole;
    if (racer->pace < (f32)racer->pace_whole) --racer->pace_whole;
    if (100.0f < racer->pace) {
        racer->pace_ratio = (f32)(1.0 - (f64)(racer->pace - 100.0f) * RATIO_ABOVE);
        racer->pace_grip = (f32)((f64)(racer->pace - 100.0f) * GRIP_ABOVE);
    } else {
        racer->pace_grip = 0.0f;
        racer->pace_ratio = (f32)((f64)(100.0f - racer->pace) * RATIO_BELOW + RATIO_BELOW_BASE);
    }
}

__attribute__((section(".recomp_patch")))
void func_80009158(void) {
    if (race_phase != PHASE_RACING || pause_menu != 0) return;
    for (counter = 1; counter <= field_size; ++counter)
        racers[counter].progress = racers[counter].lap_percent + (f32)(racers[counter].checkpoint_lap * 100);
    for (now_channel = 1; now_channel <= field_size; ++now_channel) {
        Racer *racer = &racers[now_channel];
        scratch_vehicle = vehicle_of_channel[now_channel];
        const f32 base = (f32)((f64)computer_pace - (f64)racer->grid_rank * 0.5);
        if (vehicles[scratch_vehicle].channel < FIRST_COMPUTER_CHANNEL) pace_player(racer);
        else pace_computer(racer, base);
        apply_pace(racer);
    }
}
