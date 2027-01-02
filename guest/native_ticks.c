#include "native_ticks.h"
#include "race_world.h"
#include "physics_rate.h"

#ifndef LAMBO_GUEST_VANILLA
/* When each tick of an update runs; docs/native-tick-rate.md. A retrace still comes 60
 * times a second, and the sound depends on that. So at 60 Hz each retrace has one tick.
 * At 120 Hz it has two, and the host tells when the time for the second one has come.
 * Ticks that come late are made up for, so the speed of the game does not depend on the
 * time that a picture takes. */

/* Only a race that is driven has ticks. The flight of the camera to the grid, the pause
 * menu, a replay and the title screen's demo have nothing to gain. */
s32 wanted_tick_shift(void) {
    if (game_state != STATE_RACE + RUNNING || race_phase < PHASE_COUNTDOWN || race_mode == MODE_DEMO ||
        pause_menu != 0) return 0;
    return lambo_physics_option(PHYSICS_TICK_SHIFT);
}

/* After the last tick everything is as the original game leaves it. */
void close_tick(void) {
    if (!is_last_tick()) {
        ++tick_number;
        return;
    }
    tick_number = 0;
    tick_shift = 0;
}

#define FALL 3.0f               /* what an update takes off the upward speed, vehicle_motion.c */
#define ALL_WHEELS 0xf

/* The ground under a car's four wheels, as one plane. */
static Ground ground_under(const Vehicle *car) {
    const CarShape *const shape = &car_shapes[car->category];
    f32 height[WHEELS];
    Ground ground;
    for (s32 i = 0; i < WHEELS; ++i) {
        const f32 along = shape->wheels_z[i], across = shape->wheels_x[i];
        local_x = car->position_x + along * car->facing_x + across * car->facing_z;
        local_z = car->position_z + along * car->facing_z - across * car->facing_x;
        find_ground_height();
        height[i] = local_y;
    }
    /* Wheels 0 and 2 are across from each other, and so are 1 and 3. */
    const f32 along_a = shape->wheels_z[0] - shape->wheels_z[2], along_b = shape->wheels_z[1] - shape->wheels_z[3];
    const f32 across_a = shape->wheels_x[0] - shape->wheels_x[2], across_b = shape->wheels_x[1] - shape->wheels_x[3];
    const f32 rise_a = height[0] - height[2], rise_b = height[1] - height[3];
    const f32 area = along_a * across_b - along_b * across_a;
    f32 up_along = 0.0f, up_across = 0.0f;
    if (area != 0.0f) {
        up_along = (rise_a * across_b - rise_b * across_a) / area;
        up_across = (along_a * rise_b - along_b * rise_a) / area;
    }
    ground.height = (height[0] + height[1] + height[2] + height[3]) / (f32)WHEELS;
    ground.slope_x = up_along * car->facing_x + up_across * car->facing_z;
    ground.slope_z = up_along * car->facing_z - up_across * car->facing_x;
    return ground;
}

static void note_ground(void) {
    for (now_channel = 1; now_channel <= field_size; ++now_channel) {
        const s16 car = vehicle_of_channel[now_channel];
        drawn[car].ground = ground_under(&vehicles[car]);
    }
}

void open_update(void) {
    const s32 steps = lambo_physics_option(PHYSICS_STEP_SHIFT);
    tick_number = 0;
    tick_shift = wanted_tick_shift();
    tick_step_shift = steps > tick_shift ? steps : tick_shift;
    for (s32 car = 0; car < VEHICLE_SLOTS; ++car) ticking[car].moves = 0;
    if (tick_shift != 0) note_ground();
}

/* An angle after its tangent grew by `more`. */
static void tip(f32 *to_sine, f32 *to_cosine, f32 more) {
    const f32 tangent = *to_sine / *to_cosine + more;
    *to_cosine = 1.0f / square_root(1.0f + tangent * tangent);
    *to_sine = tangent * *to_cosine;
}

/* Height and tilt follow the road once an update. So the picture of an earlier tick shows
 * each car on its way: as high and as steep as the road there makes it, or in its flight. */
void raise_cars(void) {
    if (is_last_tick()) return;
    for (now_channel = 1; now_channel <= field_size; ++now_channel) {
        const s16 index = vehicle_of_channel[now_channel];
        Vehicle *const car = &vehicles[index];
        DrawnCar *const own = &drawn[index];
        if (ticking[index].moves == CAR_RESTS) continue;
        own->height = car->position_y;
        own->pitch_sin = car->pitch_sin;
        own->pitch_cos = car->pitch_cos;
        own->roll_sin = car->roll_sin;
        own->roll_cos = car->roll_cos;
        const s32 wheels_down = car->contact & ALL_WHEELS;
        const f32 speed = wheels_down == 0 ? car->velocity_y - FALL : car->velocity_y;
        const f32 flight = speed * (f32)(tick_number + 1) / (f32)(1 << tick_shift);
        car->position_y = own->height + flight;
        /* With fewer wheels down the car is landing, and sinks faster than the road. */
        if (wheels_down != ALL_WHEELS) continue;
        const Ground ground = ground_under(car);
        const f32 climb = ground.height - own->ground.height;
        if (climb < flight - FALL) continue;
        car->position_y = own->height + climb;
        tip(&car->pitch_sin, &car->pitch_cos, own->ground.slope_z - ground.slope_z);
        tip(&car->roll_sin, &car->roll_cos, ground.slope_x - own->ground.slope_x);
    }
}

void lower_cars(void) {
    if (is_last_tick()) return;
    for (now_channel = 1; now_channel <= field_size; ++now_channel) {
        const s16 index = vehicle_of_channel[now_channel];
        Vehicle *const car = &vehicles[index];
        const DrawnCar *const own = &drawn[index];
        if (ticking[index].moves == CAR_RESTS) continue;
        car->position_y = own->height;
        car->pitch_sin = own->pitch_sin;
        car->pitch_cos = own->pitch_cos;
        car->roll_sin = own->roll_sin;
        car->roll_cos = own->roll_cos;
    }
}

/* After a long wait the game goes on from here, as the original does. */
static void owe_ticks(s32 ticks, s32 shift) {
    ticks_due += ticks;
    if (ticks_due > 1 << shift) ticks_due = 1 << shift;
}

void take_retrace(void) {
    const s32 shift = tick_number != 0 ? tick_shift : wanted_tick_shift();
    lambo_half_retrace(1);
    owe_ticks(half_tick_due + 1, shift);
    half_tick_due = shift == 2;
}

/* Every second tick of 120 Hz has no picture of its own. */
s32 has_picture(void) {
    return tick_shift < 2 || (tick_number & 1);
}

/* The first tick may use the matrices of the next picture, and the displays count in the
 * last one's picture, so both need a free task. The picture between them is left out
 * when the renderer is behind. */
static s32 may_run(s32 shift) {
    if (tasks_in_flight < TICK_SLOTS) return 1;
    if (tick_number == 0 || tick_number == (1 << shift) - 1) return 0;
    return !has_picture() || ticks_due > 1;
}

s32 next_tick(void) {
    const s32 shift = tick_number != 0 ? tick_shift : wanted_tick_shift();
    if (half_tick_due != 0 && lambo_half_retrace(0)) {
        half_tick_due = 0;
        owe_ticks(1, shift);
    }
    if (ticks_due <= 0) return NO_TICK;
    if (shift == 0) {               /* the original takes over at the next retrace */
        ticks_due = 0;
        half_tick_due = 0;
        return NO_TICK;
    }
    if (!may_run(shift)) return NO_TICK;
    --ticks_due;
    return tick_number == 0 ? TICK_OPENS_UPDATE : TICK_CONTINUES;
}
#endif
