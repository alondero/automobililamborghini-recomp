#include "display_list.h"
#include "pit_state.h"

/* Recovered USA pit scene helpers. Game thread.
 *   draw_pit_station_2, draw_pit_station_1  runtime 0x8006CAC0, 0x8006CCA4
 *   draw_pit_station_3, draw_pit_station_4  runtime 0x8006D66C, 0x8006D850
 *     draw one wheel station of the car in the pits
 *   start_pit_display  runtime 0x80070248  start a channel's pit display
 * Evidence and contracts: docs/race-helpers-source.md. */

#define NEAR_SIDE_TURN 0.01f    /* degrees */
#define FAR_SIDE_TURN 180.0f

void draw_pit_front_crew(s32 value, s32 far_side, s32 port);
void draw_pit_rear_crew(s32 value, s32 far_side, s32 port);

static void push_station(s32 port, s32 wheel, f32 degrees) {
    scratch_vehicle = (s16)vehicles[vehicle_of_channel[(u8)port + 1]].category;
    const CarShape *const shape = &car_shapes[scratch_vehicle];
    make_move_matrix(matrix_at(matrix_index), shape->wheels_x[wheel], 0.0f, shape->wheels_z[wheel]);
    draw_command(PUSH_MATRIX, matrix_physical(matrix_index));
    matrix_index += 1;
    make_turn_matrix(matrix_at(matrix_index), degrees, 0.0f, 1.0f, 0.0f);
    draw_command(MULTIPLY_MATRIX, matrix_physical(matrix_index));
    matrix_index += 1;
}

static void pop_station(void) {
    draw_command(POP_MATRIX, 0);
}

__attribute__((section(".recomp_patch")))
void draw_pit_station_2(s32 value, s32 port) {
    push_station(port, 1, NEAR_SIDE_TURN);
    draw_pit_front_crew(value, 0, (u8)port);
    pop_station();
}

__attribute__((section(".recomp_patch")))
void draw_pit_station_1(s32 value, s32 port) {
    push_station(port, 0, FAR_SIDE_TURN);
    draw_pit_front_crew(value, 1, (u8)port);
    pop_station();
}

__attribute__((section(".recomp_patch")))
void draw_pit_station_3(s32 value, s32 port) {
    push_station(port, 2, NEAR_SIDE_TURN);
    draw_pit_rear_crew(value, 0, (u8)port);
    pop_station();
}

__attribute__((section(".recomp_patch")))
void draw_pit_station_4(s32 value, s32 port) {
    push_station(port, 3, FAR_SIDE_TURN);
    draw_pit_rear_crew(value, 1, (u8)port);
    pop_station();
}

#define DISPLAY_RATE F64_AT(0x8008eb50u)
#define FUEL_SCALE F64_AT(0x8008eb58u)
#define frame_rate pit_table_word
#define EMPTY_BAR 46

static f32 unsigned_to_float(u32 value) {
    f32 result = (f32)(s32)value;
    if ((s32)value < 0) result += 4294967296.0f;
    return result;
}

__attribute__((section(".recomp_patch")))
void start_pit_display(s32 channel_argument) {
    const u32 channel = (u8)channel_argument;
    pit_engine_ticks = 0;
    pit_engine_pitch = 0.5f;
    pit_engine_pitch_step = (f32)(DISPLAY_RATE / (f64)unsigned_to_float(frame_rate));
    pit_turns[channel] = 0;
    pit_previous_turns[channel] = 0;
    for (u32 i = 0; i < 4; ++i) {
        pit_tires_fitted[channel][i] = 0;
        pit_tire_bars[channel][i] = EMPTY_BAR;
    }
    for (u32 i = 0; i < 16; ++i) pit_tire_loops[channel][i]->repeated = 0;
    pit_stage_index[channel] = 0;
    pit_signals[channel] = 0;
    pit_fuel[channel] = (s32)((f64)racers[now_channel].fuel * FUEL_SCALE);
    pit_pressure[channel] = 0;
    pit_spill_ticks[channel] = 0;
    pit_camera_key[channel] = 0;
    pit_camera_ticks[channel] = 0;
}
