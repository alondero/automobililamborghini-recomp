#include "pit_stop.h"

#define delivery_fraction work     /* of the pressure limit */

enum TireDirection { TURN_LEFT = 1, TURN_RIGHT, TURN_UP, TURN_DOWN };
#define STICK_FULL_TURN 16          /* turns of the stick that finish the tires */
#define TURNS_PER_TIRE_SHIFT 2

/* The two figures that fill up the car. Each has a loop in its script for the
 * fuelling and one at the end for the wait after it. */
#define fuel_man_actors ((Actor *)FIGURE_ACTORS(FUEL_MAN, FUEL_MAN_JOINTS, FUEL_MAN_KEYS, 1u, 0u))
#define fuel_hose_actors ((Actor *)FIGURE_ACTORS(FUEL_HOSE, FUEL_HOSE_JOINTS, FUEL_HOSE_KEYS, 1u, 0u))
#define fuel_man_keys ((Key (*)[FUEL_MAN_KEYS])FIGURE_KEYS(FUEL_MAN, FUEL_MAN_JOINTS, FUEL_MAN_KEYS, 0u))
#define fuel_hose_keys ((Key (*)[FUEL_HOSE_KEYS])FIGURE_KEYS(FUEL_HOSE, FUEL_HOSE_JOINTS, FUEL_HOSE_KEYS, 0u))
enum { MAN_FUELLING_LOOP = 16, MAN_WAITING_LOOP = 38, HOSE_FUELLING_LOOP = 18, HOSE_WAITING_LOOP = 34 };
enum { LOOP_FROM_START = 0, LOOP_ENDS = 200 };     /* a loop ends when it has repeated 200 times */
#define crew_actors ((Actor *)FIGURE_ACTORS(FRONT_CREW, FRONT_CREW_JOINTS, FRONT_CREW_KEYS, 2u, (u32)NEAR_SIDE))

/* At the next step both figures go back to the step they saved before the
 * fuelling, and to its pose. */
static void restart_fuelling(u8 slot) {
    fuel_man_keys[slot][fuel_man_actors[slot].frame + 1].flags += KEY_RESTORE_POSE;
    fuel_hose_keys[slot][fuel_hose_actors[slot].frame + 1].flags += KEY_RESTORE_POSE;
    fuel_man_actors[slot].tick = 200;       /* past the end of any step */
    fuel_hose_actors[slot].tick = 200;
}

static s8 automatic_fuel_input(s32 limit, s8 physical) {
    if (limit < 1 || limit > 44) return physical;
    s32 stick = 7;
    for (s32 candidate = 8; candidate <= 70; ++candidate) {
        if ((s32)((candidate - 7) * 0.7) >= limit - 1) break;
        stick = candidate;
    }
    return (s8)stick;
}

static void update_tire_input(u8 slot, s8 x, s8 y, s32 automatic) {
    s32 direction = pit_directions[pit_direction_index[slot]];
    if (automatic) {
        switch (direction) {
            case TURN_LEFT:  x = -60; y = 0; break;
            case TURN_RIGHT: x = 60; y = 0; break;
            case TURN_UP:    x = 0; y = 60; break;
            case TURN_DOWN:  x = 0; y = -60; break;
        }
    }
    s32 wrong = 0, correct = 0, pan = 0;
    switch (direction) {
        case TURN_RIGHT: wrong = y < -40; correct = x >= 41; pan = 0x30; break;
        case TURN_DOWN:  wrong = x < -40; correct = y < -40; pan = 0x38; break;
        case TURN_LEFT:  wrong = y >= 41; correct = x < -40; pan = 0x48; break;
        case TURN_UP:    wrong = x >= 41; correct = y >= 41; pan = 0x50; break;
    }
    if (wrong && pit_turns[slot] != 0) {
        play_pit_mistake_sound(slot);
        pit_sound = slot ? 0x50 : 0x19;
        play_sound(pit_sound, 0.5f, 0x2710, pan, 0);
        pit_turns[slot] = 0;
    }
    if (correct) {
        ++pit_turns[slot];
        pit_direction_index[slot] = (pit_direction_index[slot] + 1) & 3;
    }
}

static void update_fitted_tire(u8 slot) {
    if (pit_turns[slot] > STICK_FULL_TURN) pit_turns[slot] = STICK_FULL_TURN;
    if ((pit_previous_turns[slot] >> TURNS_PER_TIRE_SHIFT) != (pit_turns[slot] >> TURNS_PER_TIRE_SHIFT))
        pit_previous_turns[slot] = pit_turns[slot];
    s32 tire = pit_turns[slot] >> TURNS_PER_TIRE_SHIFT;
    if (tire == 0) return;
    tire = (tire + (pit_fuel[slot] & 3) + 2) & 3;
    pit_tires_fitted[slot][tire] = 1;
    scratch = tire * 4;
    for (s32 figure = 0; figure < 4; ++figure) {
        Key *const loop = pit_tire_loops[slot][scratch + figure];
        loop->repeated = loop->repeats;
    }
    /* Channel 0 is unused. */
    scratch_vehicle = vehicle_of_channel[slot + 1];
    row = vehicles[scratch_vehicle].category;
    float value = tire < 2
        ? front_tire_new(row, race_difficulty)
        : rear_tire_new(row, race_difficulty);
    if (race_difficulty == 0 && vehicles[scratch_vehicle].channel >= FIRST_COMPUTER_CHANNEL)
        value = (float)((double)value * 0.95);
    vehicles[scratch_vehicle].tire_grip[tire] = value;
}

/* USA runtime 0x8006A870, ROM 0x6B470..0x6CA74. The two original
 * button-mask arguments are unused: this routine consumes the
 * game's per-slot pressed-button arrays. Called on the game thread only. */
__attribute__((section(".recomp_patch")))
void handle_pit_stop(s8 stick_x, s8 stick_y, s32 buttons, s32 previous_buttons, u8 slot) {
    (void)buttons;
    (void)previous_buttons;
    if (slot >= 2) return;
    const s32 automatic = lambo_get_automatic_pit_stops();
    const s32 fuel_sound = slot ? 0x54 : 0x2e;
    const s32 nozzle_sound = slot ? 0x53 : 0x2d;
    switch (pit_stage_order[pit_stage_index[slot]]) {
        case PIT_ENTER:
            if (pit_restart[slot] == 0 && fuel_man_actors[slot].frame >= 10) {
                ++pit_stage_index[slot];
                pit_pressure_limit[slot] = 44 - (pit_fuel[slot] >> 7);
                pit_sound = slot ? 0x4e : 0x1d;
                play_sound(pit_sound, 1.0f, 0x6d60, CENTER_PAN, 0);
            }
            break;
        case PIT_WAIT_FOR_FUEL:
            if (fuel_man_actors[slot].frame >= 14) restart_fuelling(slot);
            if (automatic) stick_y = 8;
            if (stick_y >= 8 || (pressed_buttons(slot) & BUTTON_B)) {
                ++pit_stage_index[slot];
                play_sound(nozzle_sound, 0.5f, 0x4000, CENTER_PAN, 0);
            }
            break;
        case PIT_FUEL:
            fuel_man_keys[slot][MAN_FUELLING_LOOP].repeated = LOOP_FROM_START;
            fuel_hose_keys[slot][HOSE_FUELLING_LOOP].repeated = LOOP_FROM_START;
            pit_pressure_limit[slot] = 44 - (pit_fuel[slot] >> 7);
            if (pit_spill_ticks[slot] != 0) {
                stop_sound(fuel_sound);
                if (--pit_spill_ticks[slot] == 0) pit_pressure[slot] = 0;
            } else {
                if (automatic) stick_y = automatic_fuel_input(pit_pressure_limit[slot], stick_y);
                /* The signed-byte narrowing precedes the clamp in the ROM. */
                stick_y = (s8)(stick_y - 7);
                if (stick_y < 0) stick_y = 0;
                if (stick_y >= 64) stick_y = 63;
                if (pit_pressure[slot] >= pit_pressure_limit[slot] && fuel_man_actors[slot].frame >= 13) {
                    restart_fuelling(slot);
                    play_pit_mistake_sound(slot);
                    pit_spill_ticks[slot] = 10;
                    pit_pressure[slot] = pit_pressure_limit[slot] + 1;
                } else {
                    stick_y = (s8)(s32)((double)(float)stick_y * 0.7);
                    s32 change = stick_y - pit_pressure[slot];
                    if (change > 12) change = 12;
                    if (change < -6) change = -6;
                    pit_pressure[slot] += change;
                    if (pit_pressure[slot] > pit_pressure_limit[slot]) {
                        pit_pressure[slot] = pit_pressure_limit[slot];
                    } else if (pit_pressure[slot] > 0 && stick_y < pit_pressure_limit[slot]) {
                        delivery_fraction = (float)pit_pressure[slot] / (float)pit_pressure_limit[slot];
                        if ((double)delivery_fraction < 0.8)
                            delivery_fraction = (float)((double)delivery_fraction * 0.5);
                        else
                            delivery_fraction = (float)(((double)delivery_fraction - 0.8) * 3.0 + 0.4);
                        pit_fuel[slot] += (s32)(sine_of((float)((double)delivery_fraction * 1.57079628)) * 64.0f);
                    }
                    if (sound_in_use(fuel_sound) == 0)
                        play_sound(fuel_sound, 0.5f, 0x4268, CENTER_PAN, 0);
                }
            }
            scratch = pressed_buttons(slot) & BUTTON_B;
            if ((scratch && (pit_fuel[slot] >> 6) >= 2) || (pit_fuel[slot] >> 6) >= 46) {
                pressed_buttons(slot) &= ~scratch;
                consumed_buttons(slot) |= scratch;
                racers[now_channel].fuel = (float)((double)pit_fuel[slot] * 0.0339559);
                fuel_hose_keys[slot][HOSE_FUELLING_LOOP].repeated = LOOP_ENDS;
                fuel_man_keys[slot][MAN_FUELLING_LOOP].repeated = LOOP_ENDS;
                ++pit_stage_index[slot];
                play_sound(nozzle_sound, 0.5f, 0x2710, CENTER_PAN, 0);
                stop_sound(fuel_sound);
                pit_turns[slot] = pit_pressure[slot] = pit_pressure_limit[slot] = 0;
            }
            break;
        case PIT_TIRES:
            fuel_man_keys[slot][MAN_WAITING_LOOP].repeated = LOOP_FROM_START;
            fuel_hose_keys[slot][HOSE_WAITING_LOOP].repeated = LOOP_FROM_START;
            if (pit_turns[slot] >= 3) {
                pit_signals[slot] = 1;
                if (pit_turn_start[slot] == 0) pit_turn_start[slot] = game_tick;
                else if ((u32)(pit_turns[slot] * 8) < game_tick - pit_turn_start[slot]) {
                    if (pit_turns[slot] < STICK_FULL_TURN) pit_turns[slot] = 0;
                    else {
                        ++pit_stage_index[slot];
                        pit_sound = slot ? 0x29 : 0x2a;
                        play_sound_later(pit_sound, 0.5f, 0x7fff, 0x40, 0, 0xc3500);
                    }
                }
            } else {
                pit_signals[slot] = 0;
                pit_turn_start[slot] = game_tick;
            }
            if (control_scheme(slot) == SCHEME_WHEEL) ++pit_turns[slot];
            else update_tire_input(slot, stick_x, stick_y, automatic);
            update_fitted_tire(slot);
            break;
        case PIT_EXIT:
            if (sound_in_use(fuel_sound) != 0) stop_sound(fuel_sound);
            if (crew_actors[slot].frame >= 28) ++pit_stage_index[slot];
            break;
    }
}
