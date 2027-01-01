#include "host_settings.h"
#include "race_world.h"

/* Recovered USA catch-up control, runtime 0x80008558..0x80009920 (ROM
 * 0x9158..0xA520). The race frame calls it once an update on the game thread.
 * It measures how far every car has come, chooses a target pace for each from
 * its gap to the leader, and turns the pace into tire grip and gearing. The
 * player can choose drivers that keep a pace of their own: docs/rivals.md.
 * Evidence and contracts: docs/pace-control-source.md. */

#define field_strength index_b                  /* raises the gap a car may keep */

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

/* The player's choice of drivers. A pace of 100 or less gives a computer car the
 * gearing and grip that a player's car has, and no more. */
#define OWN_PACE_NOVICE 86.0f
#define OWN_PACE_EXPERT 93.0f
#define FIELD_SPREAD 4.0f               /* between the first driver and the last */
#define SKILL_PACE 0.5f                 /* for each percent of skill */
#define FULL_PACE 100.0f
#define PACK_LIMIT 4.0f                 /* most that the gap to a player adds or takes away */
#define PACK_PACE 0.4f                  /* for each percent of a lap */
#define PACK_STEP 0.05f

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
        racers[counter].mistake_delay -= (s16)(s32)work;
    }
}

static void pace_player(Racer *racer, s32 pace_mode) {
    if (pace_mode == RIVAL_PACE_ORIGINAL) slow_rivals(racer);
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
    if (racer->pit_view == 0) racer->mistake_delay += 2;
    reach = (f32)((f64)reach - CHASE_MARGIN);
    if (0.0 < (f64)reach) {
        if (3.0 < (f64)reach) reach = 3.0f;
        const f32 limit = pace_limit(race_difficulty, second_index);
        racer->pace_target = base + 5.0f + reach * 7.0f;
        if (limit < racer->pace_target) racer->pace_target = limit;
        racer->pace_step = (f32)((f64)reach * CHASE_STEP + CHASE_STEP_BASE);
    }
    if (race_difficulty != 0 && player_count == 1 && leader_channel == now_channel && racer->pit_view == 0)
        racer->mistake_delay += 2;
}

/* Further behind the leader than the car's rank allows. */
static void close_gap(Racer *racer, f32 base) {
    reach = reach - work;
    if (!(0.0f < reach)) return;
    if (4.0f < reach && racer->pit_view == 0) racer->mistake_delay += 4;
    if (10.0f < reach && racer->pit_view == 0) {
        racer->mistake_delay += 2;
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
        if (racer->pit_view == 0) racer->mistake_delay -= reach <= work ? 3 : 1;
    }
}

/* The same for the whole race: it depends on the driver, not on the race. */
static f32 own_pace(s32 skill) {
    const s32 drivers = field_size - player_count;
    f32 pace = race_difficulty == 0 ? OWN_PACE_NOVICE : OWN_PACE_EXPERT;
    if (drivers > 1) {
        const f32 order = (f32)(now_channel - player_count - 1) / (f32)(drivers - 1);
        pace += (order - 0.5f) * FIELD_SPREAD;
    }
    return pace + (f32)skill * SKILL_PACE;
}

/* How far the best player is ahead, in percent of a lap. */
static f32 gap_to_player(const Racer *racer) {
    f32 best = racers[1].progress;
    for (s32 channel = 2; channel <= player_count; ++channel)
        if (best < racers[channel].progress) best = racers[channel].progress;
    return best - racer->progress;
}

static f32 within(f32 value, f32 least, f32 most) {
    return value < least ? least : most < value ? most : value;
}

static void pace_rival(Racer *racer, s32 pace_mode) {
    f32 target = own_pace(lambo_rival_option(RIVAL_SKILL));
    if (pace_mode != RIVAL_PACE_PACK) {
        racer->pace = FULL_PACE < target ? FULL_PACE : target;
        set_target(racer, racer->pace, 0.0f);
        return;
    }
    target = within(target, 0.0f, FULL_PACE) + within(gap_to_player(racer) * PACK_PACE, -PACK_LIMIT, PACK_LIMIT);
    target = within(target, 0.0f, FULL_PACE);
    /* The start of a race, and a change of the setting. */
    if (racer->pace_step == 0.0f) racer->pace = target;
    set_target(racer, target, racer->pace < target ? PACK_STEP : -PACK_STEP);
}

/* A driver with a pace of their own who makes no way for some seconds goes back to the last
 * place where the car was on the road. The original leaves a car that fell off the course,
 * or stands at a wall, there for the rest of the race. */
#define STRANDED_UPDATES 240
#define CHANNELS 17                     /* the 16 cars of the largest field, from 1 */
#define MADE_WAY 0.5f                   /* percent of a lap */
#define WORLD_TO_METER 100.0f           /* waypoints are in meters, cars in centimeters */
#define FREE_ROAD 800.0f                /* centimeters to the next car, along each axis */
/* Port memory after the physics settings, by channel: docs/race-fields.md. */
#define stranded_updates S16S(0x80901480u)
#define road_waypoint S16S(0x809014c0u)
#define road_route S16S(0x80901500u)
#define road_sector S16S(0x80901540u)
#define farthest_progress F32S(0x80901580u)

static inline f32 size_of(f32 value) { return value < 0.0f ? -value : value; }

static s32 is_road_free(const Waypoint *place) {
    const f32 x = place->x * WORLD_TO_METER, z = place->z * WORLD_TO_METER;
    for (s32 channel = 1; channel <= field_size; ++channel) {
        const Vehicle *const other = &vehicles[vehicle_of_channel[channel]];
        if (channel != now_channel && size_of(other->position_x - x) < FREE_ROAD &&
            size_of(other->position_z - z) < FREE_ROAD) return 0;
    }
    return 1;
}

static void put_on_road(Racer *racer, Vehicle *car) {
    const Waypoint *const place = &waypoints[road_waypoint[now_channel]];
    const Route *const route = &routes[road_route[now_channel]];
    const s32 is_last = road_waypoint[now_channel] >= route->last;
    const Waypoint *const from = is_last ? place - 1 : place, *const to = from + 1;
    const f32 road_x = to->x - from->x, road_z = to->z - from->z;
    f32 scale = 1.0f / square_root(road_x * road_x + road_z * road_z);
    if (race_reversed != 0) scale = -scale;

    car->position_x = place->x * WORLD_TO_METER;
    car->position_z = place->z * WORLD_TO_METER;
    car->facing_x = road_x * scale;
    car->facing_z = road_z * scale;
    car->velocity_x = car->velocity_y = car->velocity_z = 0.0f;
    car->fall_speed = 0.0f;
    car->speed = 0;
    racer->route = road_route[now_channel];
    racer->waypoint = racer->next_waypoint = road_waypoint[now_channel];
    racer->sector = racer->last_sector = (s16)track_sector(scratch_vehicle, road_sector[now_channel], car->position_x, car->position_z);
    local_x = car->position_x;
    local_z = car->position_z;
    find_ground_height();
    car->position_y = local_y;
    stranded_updates[now_channel] = 0;
    farthest_progress[now_channel] = -1000.0f;
}

static void help_stranded(Racer *racer) {
    Vehicle *const car = &vehicles[scratch_vehicle];
    const s16 channel = now_channel;
    if (racer->status != RACER_RUNNING || racer->pit_view != 0 || farthest_progress[channel] + MADE_WAY < racer->progress) {
        farthest_progress[channel] = racer->progress;
        stranded_updates[channel] = 0;
    }
    if (stranded_updates[channel] == 0 && size_of(racer->across) < (f32)waypoints[racer->waypoint].width * 0.5f) {
        road_waypoint[channel] = racer->waypoint;
        road_route[channel] = racer->route;
        road_sector[channel] = racer->sector;
    }
    if (stranded_updates[channel] < STRANDED_UPDATES) ++stranded_updates[channel];
    else if (is_road_free(&waypoints[road_waypoint[channel]])) put_on_road(racer, car);
}

static void forget_stranded(void) {
    for (s32 channel = 0; channel < CHANNELS; ++channel) {
        stranded_updates[channel] = 0;
        farthest_progress[channel] = -1000.0f;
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
void update_pace_control(void) {
    if (race_phase != PHASE_RACING && lambo_rival_option(RIVAL_PACE_MODE) != RIVAL_PACE_ORIGINAL) forget_stranded();
    if (race_phase != PHASE_RACING || pause_menu != 0) return;
    const s32 pace_mode = lambo_rival_option(RIVAL_PACE_MODE);
    for (counter = 1; counter <= field_size; ++counter)
        racers[counter].progress = racers[counter].lap_percent + (f32)(racers[counter].checkpoint_lap * 100);
    for (now_channel = 1; now_channel <= field_size; ++now_channel) {
        Racer *racer = &racers[now_channel];
        scratch_vehicle = vehicle_of_channel[now_channel];
        const f32 base = (f32)((f64)computer_pace - (f64)racer->grid_rank * 0.5);
        if (vehicles[scratch_vehicle].channel < FIRST_COMPUTER_CHANNEL) pace_player(racer, pace_mode);
        else if (pace_mode != RIVAL_PACE_ORIGINAL) {
            pace_rival(racer, pace_mode);
            help_stranded(racer);
        }
        else pace_computer(racer, base);
        apply_pace(racer);
    }
}
