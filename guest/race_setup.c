#include "records.h"
#include "ghost_car.h"
#include "rom_ranges.h"

/* Recovered USA race setup, runtime 0x80005A24..0x80008208 (ROM
 * 0x6624..0x8E08). The state dispatcher calls it on the game thread once when
 * a race, championship round or attract race starts. It applies the mode's
 * rules, loads the circuit and music, resets race state, places every car on
 * the grid and adds the track's trigger and scenery objects. The symbol name
 * set_up_race is an early mislabel kept for compatibility.
 * Evidence and contracts: docs/race-setup-source.md. */

/* Rules chosen in the menus; four rounds for a championship. */
#define CHANNEL_ENTRIES 17                      /* the port's 16 cars, 1-based */

#define arcade_start_time(circuit, column) \
    S16_AT(0x801212a0u + (u32)((s32)(circuit) * 8 + (s32)(column) * 2))

/* Circuit data loaded from ROM, and the header at its start. */
#define TRACK_DATA ((TrackHeader *)0x80251800u)
#define TRACK_TEXTURES 0x80305800u
#define track_rom(circuit) S32_AT(0x80088dc0u + (u32)((s32)(circuit) * 8))
#define texture_rom(circuit) S32_AT(0x80088df0u + (u32)((s32)(circuit) * 8))
#define REVERSE_START_RECORDS 8

/* Trigger lines: eight for each circuit, ended by event -1. The first is the
 * finish line, which also places the menu's cameras. */
typedef struct {
    s16 event;
    s16 segment;
    s16 heading;            /* degrees */
    u8 unknown_06[2];
    f32 x, y, z;
} TriggerRecord;
_Static_assert(sizeof(TriggerRecord) == 0x14, "TriggerRecord stride");
#define trigger_records(circuit) ((TriggerRecord *)(0x80121390u + (u32)((s32)(circuit) * 0xa0)))

/* Music. */
#define music_of_circuit S16S(0x80088e4cu)


/* Constants stay at their ROM addresses, one for each use. */
#define MUSIC_PERCENT F64_AT(0x8008d720u)       /* 0.01 */
#define DEMO_MUSIC F64_AT(0x8008d728u)          /* 0.6 */
#define MENU_CAMERA_HEIGHT F32_AT(0x8008d730u)  /* 3000 */
#define MENU_CAMERA_RADIANS F64_AT(0x8008d738u) /* pi / 180 */
#define MENU_TARGET_X F32_AT(0x8008d740u)       /* 1500 */
#define MENU_TARGET_DROP F32_AT(0x8008d744u)    /* 3300 */
#define MENU_TARGET_Z F32_AT(0x8008d748u)       /* 1500 */
#define START_RADIANS F64_AT(0x8008d750u)       /* pi / 180 */
#define REVERSE_RADIANS F64_AT(0x8008d758u)     /* pi / 180 */
#define DEMO_TIRES ((const f64 *)0x8008d760u)                  /* 0.94, front then rear */
#define COMPUTER_TIRES ((const f64 *)0x8008d770u)              /* 0.94, front then rear */
#define SCENERY_PLACE(object, axis) F32_AT(0x8008d780u + (u32)(object) * 12u + (u32)(axis) * 4u)

/* Object spawner: returns the new object's index. */
s32 spawn_car(s32 model, s32 flags, s32 category, s32 segment, s32 texture, s32 parent,
                  f32 x, f32 y, f32 z, s32 rotation_x, s32 rotation_y, s32 rotation_z, f32 heading);

void choose_computer_cars(void);           /* choose the computer cars' models */
void load_from_rom(u32 rom_start, u32 destination, u32 size);
void reset_scene_pools(void);
void empty_skid_trails(void);
void clear_contacts(void);
void play_sound_later(s32 sound, f32 volume, s32 pitch, s32 pan, s32 effect, s32 duration);
void load_song(s32 rom_start, u32 bank_start, u32 bank_end);
void unload_music(void);
void start_music(s16 volume);
void stop_music(void);
void unpack_asset(s32 rom_start, u32 destination, s32 limit);
s32 random_number(void);            /* random number */
void set_video_mode(u32 video_mode);

/* The host may then change a one-player field to the player's setting. */
static void set_field_size(void) {
    field_size = player_count < 2 ? 6 : 4;
    lambo_race_seam(RACE_SEAM_FIELD_COUNT);
}

static void apply_arcade_rules(void) {
    race_difficulty = chosen_difficulty;
    checkpoint_index = 1;
    checkpoint_lap_now = 1;
    race_reversed = 0;
    pit_stops_enabled = 0;
    lap_count = 4;
    set_field_size();
    fourth_index = (s16)(race_difficulty * 2 + race_reversed);
    if (race_round == 0) {
        arcade_time = arcade_start_time(race_circuit, fourth_index);
        choose_computer_cars();
    } else {
        /* Later rounds carry over the time left. */
        arcade_time = (s16)(arcade_award(race_circuit, 0, fourth_index) + lambo_arcade_checkpoint_bonus() +
                            arcade_time_left + arcade_start_time(race_circuit, fourth_index));
    }
}

static void apply_time_trial_rules(void) {
    race_difficulty = chosen_difficulty;
    field_size = 1;
    pit_stops_enabled = 0;
    lap_count = 30;
    race_circuit = chosen_circuit[0];
}

static void apply_single_race_rules(void) {
    race_difficulty = chosen_difficulty;
    lap_count = chosen_laps[0];
    race_circuit = chosen_circuit[0];
    pit_stops_enabled = player_count < 3 ? chosen_pit_stops[0] : 0;
    set_field_size();
    choose_computer_cars();
}

static void apply_championship_rules(void) {
    race_difficulty = chosen_difficulty;
    race_round += 1;
    race_circuit = chosen_circuit[race_round];
    lap_count = chosen_laps[race_round];
    pit_stops_enabled = chosen_pit_stops[race_round];
    race_reversed = chosen_reversed[race_round];
    set_field_size();
    if (race_round != 1) return;
    counter = 1;
    do {
        standing_points[counter] = 0;
        counter += 1;
    } while (counter < CHANNEL_ENTRIES);
    choose_computer_cars();
}

static void apply_demo_rules(void) {
    pit_stops_enabled = 0;
    race_reversed = 0;
    field_size = 6;
    choose_computer_cars();
}

static void find_time_to_beat(void) {
    const LapRecords *const records =
        &(race_mode != MODE_TIME_TRIAL ? race_laps : trial_laps)[race_difficulty != 0];
    best_lap = records->time[race_reversed][race_circuit];
    best_lap_ticks = best_lap.part[MINUTES] * 3600 + best_lap.part[SECONDS] * 60 + best_lap.part[TICKS];
}

/* The save has no record of this course: the port keeps it. Only the loaded course tells. */
static void find_kept_time_to_beat(void) {
    const s32 kept = lambo_lap_record();
    if (kept < 0) return;
    best_lap.part[MINUTES] = (s16)(kept / 3600);
    best_lap.part[SECONDS] = (s16)(kept / 60 % 60);
    best_lap.part[TICKS] = (s16)(kept % 60);
    best_lap_ticks = kept;
}

static void load_circuit(void) {
    load_from_rom(STRINGS_ROM, STRINGS, MENU_DATA_ROM - STRINGS_ROM);
    load_from_rom(RACE_DATA_ROM, MENU_OR_RACE_DATA, RACE_DATA_ROM_END - RACE_DATA_ROM);
    unpack_asset(track_rom(race_circuit), (u32)TRACK_DATA, 0);
    unpack_asset(texture_rom(race_circuit), TRACK_TEXTURES, 0);
    track_header = TRACK_DATA;
    lambo_race_seam(RACE_SEAM_TRACK_LOADED);
}

static void start_race_music(void) {
    music_track = music_of_circuit[race_circuit];
    load_song(music_rom(music_track), 0x34cc60, 0x34f980);
    if (race_mode != MODE_DEMO) {
        scratch = (s16)(s32)((f64)(f32)track_volume[music_track] *
                             ((f64)(f32)music_volume * MUSIC_PERCENT));
    } else {
        scratch = (s16)(s32)((f64)(f32)track_volume[music_track] * DEMO_MUSIC);
    }
    start_music(scratch);
    if (player_count >= 3 || scratch == 0) stop_music();
}

static void reset_controllers(void) {
    fade_level = 0;
    fade_step = 24;
    fade_delay = 0;
    counter = 0;
    do {
        consumed_buttons(counter) = 0;
        pressed_buttons(counter) = consumed_buttons(counter);
        menu_repeat(counter) = (s16)pressed_buttons(counter);
        counter += 1;
    } while (counter < 4);
    shared_pads = 0;
    pause_menu = 0;
}

static void start_phase(void) {
    race_phase = PHASE_COUNTDOWN;
    if (race_mode != MODE_DEMO) {
        phase_timer = 0;
        start_ticks = 0;
    } else {
        start_ticks = 130;
    }
}

/* Per-player display state; the notice tables are indexed by channel. */
static void reset_displays(void) {
    scratch_word = 9499;
    counter = 0;
    do {
        rumble_intensity(counter) = 0;
        rumble_ticks(counter) = 0;
        notice[counter + 1] = 4;
        notice_ticks[counter + 1] = 60;
        turn_sign_ticks[counter + 1] = 0;
        pit_sign_ticks[counter + 1] = 0;
        notice_blocked[counter] = 0;
        lap_clock[counter].part[TICKS] = 0;
        lap_clock[counter].part[SECONDS] = 0;
        lap_clock[counter].part[MINUTES] = 0;
        own_best[counter].part[MINUTES] = 60;
        own_best[counter].part[TICKS] = 0;
        own_best[counter].part[SECONDS] = 0;
        own_best_ticks[counter] = scratch_word;
        counter += 1;
    } while (counter < 4);
}

/* Every camera first looks at the finish line from above. */
static void reset_cameras(void) {
    const TriggerRecord *line = &trigger_records(race_circuit)[0];

    if (split_layout == 1 && player_count == 2) scratch = default_distance(1, 5);
    else scratch = default_distance(1, player_count);
    counter = 0;
    do {
        camera_x[counter] = line->x;
        camera_y[counter] = line->y + MENU_CAMERA_HEIGHT;
        camera_z[counter] = line->z;
        angle = (f32)((f64)(line->heading + 90) * MENU_CAMERA_RADIANS);
        sine = sine_of(angle);
        cosine = cosine_of(angle);
        camera_target_x[counter] = camera_x[counter] + MENU_TARGET_X * sine;
        camera_target_y[counter] = camera_y[counter] - MENU_TARGET_DROP;
        camera_target_z[counter] = camera_z[counter] + MENU_TARGET_Z * cosine;
        camera_distance[counter] = (u16)scratch;
        camera_heading[counter] = 0;
        camera_course_x[counter] = 1.0f;
        camera_course_z[counter] = 0.0f;
        counter += 1;
    } while (counter < CHANNEL_ENTRIES);
    unused_8009b1ac = 0;
    unused_8009b19c = 0;
    default_rows = shadow_shape;
}

/* Three- and four-player races use the third, simpler environment. */
static void set_environment(void) {
    const Environment *environment;

    cached_light = player_count < 3 ? 0 : 2;
    environment = &track_header->environments[cached_light];
    light_x = (f32)environment->sun_x;
    light_z = (f32)environment->sun_z;
    light_along_x = environment->sun_along_x;
    light_along_z = environment->sun_along_z;
    sun_heading = environment->sun_degrees;
    fog_near = environment->near_fog;
    fog_far = environment->far_fog;
    fog_red = environment->fog_color[0];
    fog_green = environment->fog_color[1];
    fog_blue = environment->fog_color[2];
}

/* The track itself is object channel 0. */
static void add_track(void) {
    const s16 object = (s16)spawn_object(0, OBJECT_FIXED | OBJECT_TRACK | OBJECT_ALWAYS_DRAWN, 0, 0, (u32)track_header->segment_list, -1,
                                          0.0f, 1000.0f, 0.0f, 0, 0, 0);

    track_object = object;
    vehicles[object].channel = 0;
    vehicles[object].category = 0;
    track_vertices = track_header->vertex_list;
    sectors = track_header->sector_list;
    waypoints = track_header->waypoint_list;
    visibility_rows = track_header->visibility_list;
}

static void reset_racers(void) {
    unused_80098ef4 = 0;
    index_b = 0;
    pit_box_channel[2] = 0;
    pit_box_channel[1] = 0;
    pit_box_channel[0] = 0;
    counter = 0;
    do {
        Racer *racer = &racers[counter];
        racer->active = 0;
        racer->status = RACER_RUNNING;
        racer->checkpoint_lap = 0;
        racer->lap = 0;
        racer->lap_percent = 0.0f;
        racer->place = -1;
        racer->pit_view = 0;
        racer->in_tunnel = 0;
        racer->tire_sound = -1;
        racer->tire_echo = 0;
        racer->impact_delay = 0;
        racer->tire_sound_delay = 0;
        racer->pace = 100.0f;
        racer->pace_target = 100.0f;
        racer->pace_whole = race_mode != MODE_DEMO ? 65 : 100;
        racer->pace_grip = 0.0f;
        racer->pace_ratio = 1.0f;
        racer->mistake_ticks = 0;
        racer->mistake_delay = (s16)((12 - counter) * 128 + 5800);
        racer->wander_ticks = (s16)(random_number() % 300);
        racer->wander_step = (s16)(random_number() & 15);
        racer->pass_sound_delay = 200;
        racer->wrong_way_delay = 0;
        racer->pit_wanted = 0;
        racer->fuel = 100.0f;
        racer->sputter_phase = 0;
        racer->sputter_delay = 0;
        racer->fuel_warning_delay = 300;
        racer->tire_warning_delay = 300;
        counter += 1;
    } while (counter < CHANNEL_ENTRIES);
    if (race_mode == MODE_DEMO) computer_pace = 95;
    else computer_pace = race_difficulty == 0 ? 75 : 90;
}

/* A player, from 0, can have paint of their own; a computer car has player -1. */
static void add_car(s16 model, s16 player) {
    const CarModel *descriptor = &car_models[model];
    const u32 texture = lambo_car_paint(player, model, CAR_PAINT_TEXTURE), body = lambo_car_paint(player, model, CAR_PAINT_BODY);

    vehicle_of_channel[now_channel] = (s16)spawn_car(
        body != 0 ? body : (u32)descriptor->body, OBJECT_FIXED | CAR_IN_RACE, descriptor->category,
        texture != 0 ? texture : descriptor->texture, (u32)descriptor->reflection, -1,
        near_x, near_y, near_z, 0, 0, 0, angle);
}

static void fit_tires(Vehicle *vehicle) {
    vehicle->tire_grip[0] = vehicle->tire_grip[1] = front_tire_new(row, race_difficulty);
    vehicle->tire_grip[2] = vehicle->tire_grip[3] = rear_tire_new(row, race_difficulty);
}

static void fit_worn_tires(Vehicle *vehicle, const f64 *wear) {
    vehicle->tire_grip[0] = vehicle->tire_grip[1] =
        (f32)((f64)front_tire_new(row, race_difficulty) * wear[0]);
    vehicle->tire_grip[2] = vehicle->tire_grip[3] =
        (f32)((f64)rear_tire_new(row, race_difficulty) * wear[1]);
}

static void add_player(s16 entrant) {
    Racer *racer = &racers[now_channel];
    Vehicle *vehicle;

    row = chosen_models[entrant];
    add_car(row, entrant);
    vehicle = &vehicles[last_object];
    vehicle->channel = (s16)(entrant + 1);
    row = car_models[chosen_models[entrant]].category;
    if (race_mode != MODE_DEMO) {
        racer->pace_whole = 100;
        fit_tires(vehicle);
        vehicle->manual_gearbox = chosen_manual_gearbox[entrant];
    } else {
        racer->pace_whole = 103;
        racer->pace = (f32)racer->pace_whole;
        racer->pace_step = 0.0f;
        fit_worn_tires(vehicle, DEMO_TIRES);
    }
    play_sound_later(entrant + 62, 0.25f, 0x4650, CENTER_PAN, 0, 500000);
}

static void add_computer_car(s16 entrant) {
    Vehicle *vehicle;

    row = computer_models[entrant];
    add_car(row, -1);
    vehicle = &vehicles[last_object];
    vehicle->channel = (s16)(entrant + FIRST_COMPUTER_CHANNEL);
    vehicle->manual_gearbox = 0;
    row = car_models[computer_models[entrant]].category;
    if ((race_difficulty == 0 && pit_stops_enabled != 0) || race_mode == MODE_DEMO) {
        fit_worn_tires(vehicle, COMPUTER_TIRES);
    } else {
        fit_tires(vehicle);
    }
}

/* Put one entrant on the grid with its camera behind it. */
static void add_entrant(s16 entrant) {
    const StartRecord *start;
    Racer *racer;
    Vehicle *vehicle;
    s16 place, slot;

    now_channel = (s16)(entrant + 1);
    place = (s16)lambo_race_grid_place(entrant);
    slot = race_reversed == 0 ? place : (s16)(place + REVERSE_START_RECORDS);
    start = &track_header->starts[(s16)lambo_race_grid_slot(place, slot)];
    if (race_reversed == 0) angle = (f32)((f64)(f32)start->heading * START_RADIANS);
    else angle = (f32)((f64)(f32)(start->heading + 180) * REVERSE_RADIANS);
    near_x = (f32)start->x;
    near_y = (f32)start->y;
    near_z = (f32)start->z;
    camera_heading[now_channel] = (s16)start->heading;
    camera_course_x[now_channel] = sine_of(angle);
    camera_course_z[now_channel] = cosine_of(angle);
    if (entrant < player_count) add_player(entrant);
    else add_computer_car(entrant);

    racer = &racers[now_channel];
    vehicle = &vehicles[last_object];
    racer->active = 1;
    racer->last_sector = start->sector;
    racer->sector = start->sector;
    racer->route = (s16)start->route;
    racer->next_waypoint = start->waypoint;
    racer->waypoint = start->waypoint;
    racer->grid_rank = (s16)(field_size - place);
    racer->rank = racer->grid_rank;
    local_x = (f32)start->x;
    local_z = (f32)start->z;
    find_ground_height();
    vehicle->position_y = local_y;
    camera_view[now_channel] = player_count < 3 ? 1 : 2;
    camera_ceiling[now_channel] = (s16)(s32)(local_y + 1000.0f);
    camera_y[now_channel] = (f32)camera_ceiling[now_channel];
    camera_x[now_channel] = vehicle->position_x - vehicle->facing_x * lambo_race_camera_distance(900.0f);
    camera_z[now_channel] = vehicle->position_z - vehicle->facing_z * lambo_race_camera_distance(900.0f);
}

static void fill_grid(void) {
    s16 entrant;

    lambo_race_seam(RACE_SEAM_GRID_BEGIN);
    for (entrant = 0; entrant < field_size; ++entrant) add_entrant(entrant);
    lambo_race_seam(RACE_SEAM_GRID_END);
}

static void add_trigger(const TriggerRecord *trigger) {
    last_object = (s16)spawn_object(0, OBJECT_FIXED | OBJECT_ALWAYS_DRAWN | OBJECT_BANNER, 13, trigger->segment, 0, -1,
                                     trigger->x, trigger->y, trigger->z, 0, trigger->heading, 0);
    vehicles[last_object].speed = trigger->event;
}

/* Arcade adds the checkpoints; other modes only the finish line. */
static void add_triggers(void) {
    const TriggerRecord *trigger = trigger_records(race_circuit);

    if (race_mode == MODE_ARCADE) {
        for (; trigger->event != -1; ++trigger) add_trigger(trigger);
    } else {
        add_trigger(trigger);
    }
}

/* The moving scenery of circuit 3: a model, the track segment it stands on and
 * its picture. What the five show has not been checked. */
#define SCENERY_A 0x8008acc0u
#define SCENERY_B(number) (0x8008c0a8u + (number) * 0x20u)     /* four of one kind */
#define SCENERY_A_PICTURE 0x8011f3c8u
#define SCENERY_B_PICTURE 0x8008c128u

static void add_scenery_object(u32 model, s32 segment, u32 texture, u32 place) {
    spawn_object(model, OBJECT_MOVING | OBJECT_TEXTURE_WINDOW | OBJECT_ALWAYS_DRAWN, CHANNEL_SCENERY, segment, texture, -1, SCENERY_PLACE(place, 0), SCENERY_PLACE(place, 1),
                  SCENERY_PLACE(place, 2), 0, 0, 0);
}

static void add_scenery(void) {
    if (race_circuit != 3) return;
    add_scenery_object(SCENERY_A, 44, SCENERY_A_PICTURE, 0);
    add_scenery_object(SCENERY_B(0), 56, SCENERY_B_PICTURE, 1);
    add_scenery_object(SCENERY_B(1), 57, SCENERY_B_PICTURE, 2);
    add_scenery_object(SCENERY_B(2), 58, SCENERY_B_PICTURE, 3);
    add_scenery_object(SCENERY_B(3), 59, SCENERY_B_PICTURE, 4);
}

__attribute__((section(".recomp_patch")))
void set_up_race(void) {
    lambo_race_seam(RACE_SEAM_SETUP_BEGIN);
    unload_music();
    switch (race_mode) {
    case MODE_TIME_TRIAL: apply_time_trial_rules(); break;
    case MODE_ARCADE: apply_arcade_rules(); break;
    case MODE_SINGLE_RACE: apply_single_race_rules(); break;
    case MODE_CHAMPIONSHIP: apply_championship_rules(); break;
    case MODE_DEMO: apply_demo_rules(); break;
    default: break;
    }
    find_time_to_beat();
    load_circuit();
    find_kept_time_to_beat();
    start_race_music();
    if (television_type == NTSC) set_video_mode(VIDEO_MODE_NTSC_RACE);
    else if (television_type == MPAL) set_video_mode(VIDEO_MODE_MPAL_RACE);
    reset_controllers();
    reset_scene_pools();
    empty_skid_trails();
    clear_contacts();
    start_phase();
    reset_displays();
    reset_cameras();
    set_environment();
    add_track();
    reset_racers();
    fill_grid();
    add_triggers();
    add_scenery();
    add_ghost_car();
    play_sound(1, 0.5f, 0x4002, CENTER_PAN, 0);
}
