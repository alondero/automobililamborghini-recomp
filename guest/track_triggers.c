#include "race_world.h"

/* Recovered USA track trigger handler, runtime 0x8002A294..0x8002C77C (ROM
 * 0x2AE94..0x2D37C). The trigger scan calls it on the game thread when the
 * current car touches a trigger line, with the line's event number and whether
 * the car crossed it in the racing direction. It runs the finish line, arcade
 * checkpoints, pit entry and the roadside signs.
 * Evidence and contracts: docs/track-triggers-source.md. */

enum {
    EVENT_FINISH_LINE = 1,
    EVENT_PIT_ENTRY_FORWARD = 5,    /* computer cars choose the pit lane */
    EVENT_PIT_ENTRY_REVERSE = 6,
    EVENT_CHECKPOINT_FIRST = 15,
    EVENT_CHECKPOINT_LAST = 17,
    EVENT_PIT_STOP_FORWARD = 18,    /* any car reaches the pit box */
    EVENT_PIT_STOP_REVERSE = 19,
    EVENT_TURN_SIGN_FIRST = 20,
    EVENT_TURN_SIGN_LAST = 25,
    EVENT_PIT_SIGN_FIRST = 26,
    EVENT_PIT_SIGN_LAST = 27
};

/* Sign displays, one per channel: which sign, and the updates it stays. */
#define turn_sign S16S(0x800986ceu)
#define turn_sign_ticks S16S(0x800986deu)
#define pit_sign S16S(0x800986eeu)
#define pit_sign_ticks S16S(0x800986feu)
#define D_80098716 S16S(0x80098716u)
#define D_80098726 S16S(0x80098726u)
#define D_800CE7B8 S16_AT(0x800ce7b8u)


/* Channels of the computer cars that hold the two pit boxes; 0 is free. */
#define pit_box_a S16_AT(0x80098efcu)
#define pit_box_b S16_AT(0x80098f00u)

/* Arcade time awards in seconds: 0x20 bytes for each circuit, 8 for each
 * checkpoint, then difficulty and direction. */
#define arcade_award(circuit, checkpoint, column) \
    S16_AT(0x801212d0u + (u32)((s32)(circuit) * 0x20 + (s32)(checkpoint) * 8 + (s32)(column) * 2))
#define checkpoint_count S16S(0x800894d8u)

/* The result table has 0x60 bytes for each channel and one record for each
 * championship round. */
#define total_time(racer_index) ((RaceTime *)(0x80098cb0u + (u32)((s32)(racer_index) * 8)))
#define result_time(racer_index, round) \
    ((RaceTime *)(0x80098cd8u + (u32)((s32)(racer_index) * 0x60 + (s32)(round) * 8)))

#define FORWARD_X_SCALE F64_AT(0x8008dd58u) /* 0.01 */
#define FORWARD_Z_SCALE F64_AT(0x8008dd60u) /* 0.01 */
#define REVERSE_X_SCALE F64_AT(0x8008dd68u) /* 0.01 */
#define REVERSE_Z_SCALE F64_AT(0x8008dd70u) /* 0.01 */

void func_8002A228(s16 vehicle);
void func_8005482C(s32 racer_index);
void func_8006AB20(s32 racer_index);

static s32 is_player(void) {
    return vehicles[now_vehicle].channel < FIRST_COMPUTER_CHANNEL;
}

static void end_race(s16 updates) {
    race_phase = 5;
    phase_timer = updates;
}

/* Stop the clock for the current channel and file its time. */
static void file_time(s32 round) {
    func_8005482C(now_channel - 1);
    *result_time(now_channel - 1, round) = *total_time(now_channel - 1);
}

static void take_place(void) {
    racers[now_channel].place = racers[now_channel].rank;
    if (racers[now_channel].rank == 1) {
        func_80066F84(SOUND_WINNER, 0.5f, FULL_PITCH, CENTER_PAN, 0);
    }
}

static void clear_signs(void) {
    racers[now_channel].field_2e = 2000;
    D_80098716[now_channel] = 0;
    D_80098726[now_channel] = 0;
}

static void announce_checkpoint(void) {
    func_80066F84(SOUND_CHECKPOINT, 0.5f, FULL_PITCH, CENTER_PAN, 0);
    notice[viewport_port + 1] = NOTICE_CHECKPOINT;
    notice_ticks[viewport_port + 1] = 30;
}

/* Arcade: the line is a checkpoint until the last lap is complete. */
static void cross_arcade_line(void) {
    Racer *racer = &racers[now_channel];

    if (checkpoint_index != 0 || racer->checkpoint_lap != checkpoint_lap_now) return;
    if (racer->lap <= lap_count) {
        D_8009870A = (s16)(race_difficulty * 2 + race_reversed);
        arcade_time += arcade_award(race_circuit, 0, D_8009870A);
        if (race_reversed == 0) checkpoint_index += 1;
        else checkpoint_index = 3;
        announce_checkpoint();
    } else if (racer->status == RACER_RUNNING) {
        take_place();
        racer->status = RACER_FINISHED;
        clear_signs();
        arcade_time_left = arcade_time;
        file_time(race_round);
        if (player_count == 1 ||
            (racers[1].status == RACER_FINISHED && racers[2].status == RACER_FINISHED)) end_race(600);
    } else if (racer->status == RACER_TIMED_OUT) {
        racer->status = RACER_FINISHED;
        clear_signs();
        file_time(race_round);
        end_race(600);
    }
}

/* The race ends when every player has finished, or three of four. */
static void end_when_players_finish(void) {
    if (player_count < 3) {
        counter = 1;
        scratch = 0;
        while (counter <= player_count) {
            if (racers[counter].status == RACER_FINISHED) scratch += 1;
            counter += 1;
        }
        if (scratch == player_count) end_race(400);
    } else {
        counter = 1;
        scratch = 0;
        do {
            if (racers[counter].status == RACER_FINISHED) scratch += 1;
            counter += 1;
        } while (counter < 5);
        if (scratch >= 3) end_race(200);
    }
}

static void cross_lap_line(void) {
    Racer *racer = &racers[now_channel];

    if (racer->lap == lap_count + 1) {
        take_place();
        racer->status = RACER_FINISHED;
        racer->place = racer->rank;
        racer->pit_view = 0;
        camera_heading[now_channel] = 0;
        clear_signs();
        /* Unlike the other finishes, this one files under the round before. */
        file_time(race_round - 1);
        end_when_players_finish();
    } else if (racer->lap == lap_count && notice[now_channel] == 0) {
        notice[now_channel] = NOTICE_FINAL_LAP;
        notice_ticks[now_channel] = 60;
    }
}

static void cross_finish_line(void) {
    func_8002A228(now_vehicle);
    if (is_player()) {
        if (race_mode == MODE_ARCADE) cross_arcade_line();
        else if (race_mode == MODE_SINGLE_RACE || race_mode == MODE_CHAMPIONSHIP) cross_lap_line();
    } else if (racers[now_channel].lap == lap_count + 1) {
        racers[now_channel].status = RACER_FINISHED;
        racers[now_channel].place = racers[now_channel].rank;
        if (player_count == 3) file_time(race_round);
    }
}

static void count_checkpoint_lap(void) {
    if (lap_count >= checkpoint_lap_now) checkpoint_lap_now += 1;
}

static void cross_checkpoint(s32 event) {
    scratch = (s16)(event - (EVENT_CHECKPOINT_FIRST - 1));
    if (race_mode != MODE_ARCADE || !is_player() || checkpoint_index != scratch ||
        racers[now_channel].checkpoint_lap != checkpoint_lap_now) return;
    D_8009870A = (s16)(race_difficulty * 2 + race_reversed);
    arcade_time += arcade_award(race_circuit, scratch, D_8009870A);
    if (race_reversed == 0) {
        checkpoint_index += 1;
        if (checkpoint_index == checkpoint_count[race_circuit]) {
            checkpoint_index = 0;
            count_checkpoint_lap();
        }
    } else {
        checkpoint_index -= 1;
        if (checkpoint_index < 0) {
            checkpoint_index = (s16)(checkpoint_count[race_circuit] - 1);
            count_checkpoint_lap();
        }
    }
    announce_checkpoint();
}

static void release_pit_box(void) {
    if (pit_box_a == now_channel) pit_box_a = 0;
    else if (pit_box_b == now_channel) pit_box_b = 0;
}

/* Send the current computer car down the linked pit route. */
static void follow_pit_route(Racer *racer, s32 reversed) {
    if (reversed) {
        part_index = routes[part_index].pit_reverse;
        racer->route = part_index;
        reverse_waypoint = routes[part_index].last;
        racer->next_waypoint = reverse_waypoint;
    } else {
        part_index = routes[part_index].pit_forward;
        racer->route = part_index;
        from_waypoint = routes[part_index].first;
        racer->next_waypoint = from_waypoint;
    }
}

/* Park the car short of its box, facing into it, and open the pit view.
 * Player 1 has box 1, player 2 has box 2 and computer cars 0 and 2; reversed
 * circuits swap the players' boxes. */
static void stop_in_pit(s32 reversed) {
    Vehicle *vehicle = &vehicles[now_vehicle];
    Racer *racer = &racers[now_channel];
    const PitPlace *place;
    f32 heading_x, heading_z;

    part_index = racer->route;
    delta_x = (f32)((f64)vehicle->position_x * (reversed ? REVERSE_X_SCALE : FORWARD_X_SCALE) -
                    (f64)waypoints[from_waypoint].x);
    delta_z = (f32)((f64)vehicle->position_z * (reversed ? REVERSE_Z_SCALE : FORWARD_Z_SCALE) -
                    (f64)waypoints[from_waypoint].z);
    work = func_80075720(delta_x * delta_x + delta_z * delta_z);
    if (vehicle->channel < FIRST_COMPUTER_CHANNEL) {
        if ((f64)waypoints[from_waypoint].width * 0.5 < (f64)work) return;
        func_8006AB20(now_channel - 1);
        racer->field_2e = 20;
        counter = reversed ? (s16)(2 - now_channel) : now_channel;
    } else {
        racer->status = RACER_RUNNING;
        if ((f64)waypoints[from_waypoint].width * 0.5 < (f64)work) {
            /* Missed the box: rejoin the circuit. */
            follow_pit_route(racer, reversed);
            release_pit_box();
            return;
        }
        if (pit_box_a == now_channel) counter = 0;
        if (pit_box_b == now_channel) counter = 2;
    }
    racer->pit_view += 1;
    place = pit_place(race_circuit, counter);
    angle = place->heading;
    sine = func_80075730(angle);
    cosine = func_800758F0(angle);
    heading_x = reversed ? -sine : sine;
    heading_z = reversed ? -cosine : cosine;
    vehicle->position_x = place->x - 1000.0f * heading_x;
    vehicle->position_y = place->y;
    vehicle->position_z = place->z - 1000.0f * heading_z;
    vehicle->facing_x = heading_x;
    vehicle->facing_z = heading_z;
    vehicle->yaw_sin = 0.0f;
    vehicle->yaw_cos = 1.0f;
    vehicle->velocity_x = 100.0f * heading_x;
    vehicle->velocity_y = 0.0f;
    vehicle->velocity_z = 100.0f * heading_z;
    vehicle->steering_demand = 0;
}

/* Two boxes are open to computer cars in a one-player race, otherwise one. */
static s32 claim_pit_box(void) {
    if (player_count == 1) {
        if (pit_box_a != 0 && pit_box_b != 0) return 0;
        if (pit_box_a == 0) pit_box_a = now_channel;
        else pit_box_b = now_channel;
    } else {
        if (pit_box_a != 0) return 0;
        pit_box_a = now_channel;
    }
    return 1;
}

static void consider_pit_entry(s32 reversed) {
    Racer *racer = &racers[now_channel];

    if (is_player()) return;
    if (racer->pit_wanted == 0) {
        racer->field_30 = 0;
        if (racer->field_2e > 0) racer->field_2e += 500;
        else racer->field_2e = 500;
        return;
    }
    if (racer->lap == lap_count) return;
    /* Harder computer cars stay out near the end while they hold their place. */
    if (race_difficulty != 0 && racer->lap >= lap_count - 1 &&
        racer->rank - racer->grid_rank < 2 && 12.0f < racer->fuel) return;
    if (!claim_pit_box()) return;
    part_index = racer->route;
    follow_pit_route(racer, reversed);
    racer->waypoint = racer->next_waypoint;
    racer->field_30 = 0;
    racer->field_2e += 500;
    racer->status = RACER_ENTERING_PIT;
}

__attribute__((section(".recomp_patch")))
void func_8002AE94(s32 event_argument, s32 crossed_argument) {
    const s16 event = (s16)event_argument;
    const s16 crossed = (s16)crossed_argument;

    switch (event) {
    case EVENT_FINISH_LINE:
        if (crossed) cross_finish_line();
        break;
    case EVENT_PIT_ENTRY_FORWARD:
        if (crossed && race_reversed == 0) consider_pit_entry(0);
        break;
    case EVENT_PIT_ENTRY_REVERSE:
        if (crossed && race_reversed != 0) consider_pit_entry(1);
        break;
    case EVENT_CHECKPOINT_FIRST ... EVENT_CHECKPOINT_LAST:
        if (crossed) cross_checkpoint(event);
        break;
    case EVENT_PIT_STOP_FORWARD:
        if (crossed && pit_stops_enabled != 0 && race_reversed == 0) stop_in_pit(0);
        break;
    case EVENT_PIT_STOP_REVERSE:
        if (crossed && pit_stops_enabled != 0 && race_reversed != 0) stop_in_pit(1);
        break;
    case EVENT_TURN_SIGN_FIRST ... EVENT_TURN_SIGN_LAST:
        if (D_800CE7B8 == 0 && race_reversed == 0 && is_player() && vehicles[now_vehicle].speed >= 61) {
            turn_sign[now_channel] = (s16)(event - EVENT_TURN_SIGN_FIRST);
            turn_sign_ticks[now_channel] = 45;
        }
        break;
    case EVENT_PIT_SIGN_FIRST ... EVENT_PIT_SIGN_LAST:
        if (is_player() && race_reversed == 0 && pit_stops_enabled != 0) {
            pit_sign[now_channel] = (s16)(event - EVENT_PIT_SIGN_FIRST);
            pit_sign_ticks[now_channel] = 45;
        }
        break;
    default:
        break;
    }
}
