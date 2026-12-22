#include "race_world.h"

/* Recovered USA race setup, runtime 0x80005A24..0x80008208 (ROM
 * 0x6624..0x8E08). The state dispatcher calls it on the game thread once when
 * a race, championship round or attract race starts. It applies the mode's
 * rules, loads the circuit and music, resets race state, places every car on
 * the grid and adds the track's trigger and scenery objects. The symbol name
 * boot_pad_apply_calibration is an early mislabel kept for compatibility.
 * Evidence and contracts: docs/race-setup-source.md. */

/* Rules chosen in the menus; four rounds for a championship. */
#define chosen_difficulty S16_AT(0x800ce7a4u)
#define chosen_circuit S16S(0x800ce6c0u)
#define chosen_laps S16S(0x800ce6e0u)
#define chosen_reversed S16S(0x800ce700u)
#define chosen_pit_stops S16S(0x800ce720u)
#define chosen_models S16S(0x800ce7e8u)
#define chosen_manual_gearbox S16S(0x800ce7f8u)
#define computer_models S16S(0x80901000u)       /* relocated from 0x80098228 */
#define championship_points S16S(0x80901200u)   /* relocated from 0x800CE740 */
#define CHANNEL_ENTRIES 17                      /* the port's 16 cars, 1-based */

#define arcade_start_time(circuit, column) \
    S16_AT(0x801212a0u + (u32)((s32)(circuit) * 8 + (s32)(column) * 2))
#define arcade_lap_award(circuit, column) \
    S16_AT(0x801212d0u + (u32)((s32)(circuit) * 0x20 + (s32)(column) * 2))

/* Best times: 8 bytes for each circuit, 0x30 for each direction. */
#define RACE_TIMES_NOVICE 0x800a4172u
#define RACE_TIMES_EXPERT 0x800a427au
#define TRIAL_TIMES_NOVICE 0x800a4616u
#define TRIAL_TIMES_EXPERT 0x800a471eu
#define time_to_beat ((RaceTime *)0x80098838u)
#define ticks_to_beat S32_AT(0x80098844u)

/* Circuit data loaded from ROM, and the header at its start. */
#define TRACK_DATA 0x80251800u
#define TRACK_TEXTURES 0x80305800u
#define track_header U32_AT(0x80098238u)
#define track_rom(circuit) S32_AT(0x80088dc0u + (u32)((s32)(circuit) * 8))
#define texture_rom(circuit) S32_AT(0x80088df0u + (u32)((s32)(circuit) * 8))
typedef struct {
    s32 x, y, z;
    s32 heading;            /* degrees */
    s16 field_10;
    s16 sector;
    s32 route;
    s16 field_18;
    s16 waypoint;
} StartRecord;
_Static_assert(sizeof(StartRecord) == 0x1c, "StartRecord stride");
#define start_records ((StartRecord *)(track_header + 0x14u))
#define REVERSE_START_RECORDS 8
typedef struct {
    f32 field_00, field_04;
    s16 field_08, field_0a, field_0c, field_0e, field_10;
    u8 field_12, field_13, field_14;
    u8 unknown_15[7];
} SkyRecord;
_Static_assert(sizeof(SkyRecord) == 0x1c, "SkyRecord stride");
#define sky_records ((SkyRecord *)(track_header + 0x1d8u))

/* Trigger lines: eight for each circuit, ended by event -1. The first is the
 * finish line, which also places the menu's cameras. */
typedef struct {
    s16 event;
    s16 field_02;
    s16 heading;            /* degrees */
    u8 unknown_06[2];
    f32 x, y, z;
} TriggerRecord;
_Static_assert(sizeof(TriggerRecord) == 0x14, "TriggerRecord stride");
#define trigger_records(circuit) ((TriggerRecord *)(0x80121390u + (u32)((s32)(circuit) * 0xa0)))

/* Car model descriptor. */
typedef struct {
    s16 category;
    u8 unknown_02[2];
    s32 field_04, field_08, field_0c;
    u8 unknown_10[8];
} ModelDescriptor;
_Static_assert(sizeof(ModelDescriptor) == 0x18, "ModelDescriptor stride");
#define model_descriptors ((ModelDescriptor *)0x8013d490u)

/* Music. */
#define music_track S16_AT(0x800a2be4u)
#define music_setting S16_AT(0x800a2be0u)       /* percent */
#define music_of_circuit S16S(0x80088e4cu)
#define music_rom(track) S32_AT(0x80088e20u + (u32)((s32)(track) * 4))
#define music_volume S16S(0x80088e3cu)

#define television_type S32_AT(0x80000300u)
#define last_object S16_AT(0x800b6782u)         /* set by both object spawners */
#define default_distance(view, column) \
    S16_AT(0x8013e610u + (u32)((s32)(view) * 12 + (s32)(column) * 2))
#define sky_record_index S16_AT(0x800a2fa0u)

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
#define DEMO_TIRES 0x8008d760u                  /* 0.94, front then rear */
#define COMPUTER_TIRES 0x8008d770u              /* 0.94, front then rear */
#define SCENERY_PLACE(object, axis) F32_AT(0x8008d780u + (u32)(object) * 12u + (u32)(axis) * 4u)

/* Object spawners: they return the new object's index. */
s32 func_80011F70(u32 model, s32 flags, s32 kind, s32 variant, u32 texture, s32 parent,
                  f32 x, f32 y, f32 z, s32 rotation_x, s32 rotation_y, s32 rotation_z);
s32 func_80013328(s32 model, s32 flags, s32 category, s32 variant, s32 texture, s32 parent,
                  f32 x, f32 y, f32 z, s32 rotation_x, s32 rotation_y, s32 rotation_z, f32 heading);

void func_8000637C(void);           /* choose the computer cars' models */
void func_80008E08(u32 rom_start, u32 destination, u32 size);
void func_80011710(void);
void func_80015044(void);
void func_80065710(void);
void func_800670BC(s32 sound, f32 volume, s32 pitch, s32 pan, s32 effect, s32 duration);
void func_800674C0(s32 rom_start, u32 bank_start, u32 bank_end);
void func_80067630(void);
void func_80067658(s16 volume);
void func_800676B4(void);
void func_80068390(s32 rom_start, u32 destination, s32 flags);
s32 func_80075C30(void);            /* random number */
void func_80075C60(u32 video_mode);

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
    D_8009870A = (s16)(race_difficulty * 2 + race_reversed);
    if (race_round == 0) {
        arcade_time = arcade_start_time(race_circuit, D_8009870A);
        func_8000637C();
    } else {
        /* Later rounds carry over the time left. */
        arcade_time = (s16)(arcade_lap_award(race_circuit, D_8009870A) + arcade_time_left +
                            arcade_start_time(race_circuit, D_8009870A));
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
    func_8000637C();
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
        championship_points[counter] = 0;
        counter += 1;
    } while (counter < CHANNEL_ENTRIES);
    func_8000637C();
}

static void apply_demo_rules(void) {
    pit_stops_enabled = 0;
    race_reversed = 0;
    field_size = 6;
    func_8000637C();
}

static void find_time_to_beat(void) {
    u32 table;

    if (race_mode != MODE_TIME_TRIAL) table = race_difficulty == 0 ? RACE_TIMES_NOVICE : RACE_TIMES_EXPERT;
    else table = race_difficulty == 0 ? TRIAL_TIMES_NOVICE : TRIAL_TIMES_EXPERT;
    *time_to_beat = *(RaceTime *)(table + (u32)(race_reversed * 0x30 + race_circuit * 8));
    ticks_to_beat = time_to_beat->field[1] * 3600 + time_to_beat->field[2] * 60 + time_to_beat->field[3];
}

static void load_circuit(void) {
    func_80008E08(0xd8fc0, 0x80179860, 0x149610 - 0xd8fc0);
    func_80008E08(0x159180, 0x801e9eb0, 0x17ef80 - 0x159180);
    func_80068390(track_rom(race_circuit), TRACK_DATA, 0);
    func_80068390(texture_rom(race_circuit), TRACK_TEXTURES, 0);
    track_header = TRACK_DATA;
    lambo_race_seam(RACE_SEAM_TRACK_LOADED);
}

static void start_music(void) {
    music_track = music_of_circuit[race_circuit];
    func_800674C0(music_rom(music_track), 0x34cc60, 0x34f980);
    if (race_mode != MODE_DEMO) {
        scratch = (s16)(s32)((f64)(f32)music_volume[music_track] *
                             ((f64)(f32)music_setting * MUSIC_PERCENT));
    } else {
        scratch = (s16)(s32)((f64)(f32)music_volume[music_track] * DEMO_MUSIC);
    }
    func_80067658(scratch);
    if (player_count >= 3 || scratch == 0) func_800676B4();
}

static void reset_controllers(void) {
    S16_AT(0x800a2d08u) = 0;
    S16_AT(0x800a2d04u) = 24;
    S16_AT(0x800a2d06u) = 0;
    counter = 0;
    do {
        S16S(0x800a39f8u)[counter] = 0;
        S16S(0x800a3a00u)[counter] = S16S(0x800a39f8u)[counter];
        S16S(0x800a3a08u)[counter] = S16S(0x800a3a00u)[counter];
        counter += 1;
    } while (counter < 4);
    S16_AT(0x800a3a28u) = 0;
    pause_menu = 0;
}

static void start_phase(void) {
    race_phase = 2;
    if (race_mode != MODE_DEMO) {
        phase_timer = 0;
        S16_AT(0x800ce7c4u) = 0;
    } else {
        S16_AT(0x800ce7c4u) = 130;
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
        S16S(0x800986e0u)[counter] = 0;
        S16S(0x80098700u)[counter] = 0;
        S16S(0x800987e8u)[counter] = 0;
        S16S(0x8009876eu)[counter * 4] = 0;
        S16S(0x8009876cu)[counter * 4] = 0;
        S16S(0x8009876au)[counter * 4] = 0;
        S16S(0x800987fau)[counter * 4] = 60;
        S16S(0x800987feu)[counter * 4] = 0;
        S16S(0x800987fcu)[counter * 4] = 0;
        S32_AT(0x80098820u + (u32)(counter * 4)) = scratch_word;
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
        sine = func_80075730(angle);
        cosine = func_800758F0(angle);
        target_x[counter] = camera_x[counter] + MENU_TARGET_X * sine;
        target_y[counter] = camera_y[counter] - MENU_TARGET_DROP;
        target_z[counter] = camera_z[counter] + MENU_TARGET_Z * cosine;
        camera_distance[counter] = (u16)scratch;
        camera_heading[counter] = 0;
        camera_course_x[counter] = 1.0f;
        camera_course_z[counter] = 0.0f;
        counter += 1;
    } while (counter < CHANNEL_ENTRIES);
    S16_AT(0x8009b1acu) = 0;
    S16_AT(0x8009b19cu) = 0;
    U32_AT(0x800b9814u) = 0x8013d2d8u;
}

/* Three- and four-player races use the third, simpler sky record. */
static void set_sky(void) {
    const SkyRecord *sky;

    sky_record_index = player_count < 3 ? 0 : 2;
    sky = &sky_records[sky_record_index];
    F32_AT(0x800a2fa8u) = (f32)sky->field_08;
    F32_AT(0x800a2facu) = (f32)sky->field_0a;
    F32_AT(0x800a2fb0u) = sky->field_00;
    F32_AT(0x800a2fb4u) = sky->field_04;
    S16_AT(0x800a2fb8u) = sky->field_0c;
    S16_AT(0x800a39c0u) = sky->field_0e;
    S16_AT(0x800a39c2u) = sky->field_10;
    U8_AT(0x800a39c4u) = sky->field_12;
    U8_AT(0x800a39c5u) = sky->field_13;
    U8_AT(0x800a39c6u) = sky->field_14;
}

/* The track itself is object channel 0. */
static void add_track(void) {
    const s16 object = (s16)func_80011F70(0, 0x601, 0, 0, U32_AT(track_header), -1,
                                          0.0f, 1000.0f, 0.0f, 0, 0, 0);

    S16_AT(0x800ce67cu) = object;
    vehicles[object].channel = 0;
    vehicles[object].category = 0;
    S32_AT(0x800bf1c0u) = S32_AT(track_header + 0x10);
    S32_AT(0x800bf1c4u) = S32_AT(track_header + 0x0c);  /* sectors */
    S32_AT(0x800bf1c8u) = S32_AT(track_header + 0x08);  /* waypoints */
    S32_AT(0x800ce678u) = S32_AT(track_header + 0x04);
}

static void reset_racers(void) {
    S16_AT(0x80098ef4u) = 0;
    S16_AT(0x80098732u) = 0;
    S16_AT(0x80098f00u) = 0;
    S16_AT(0x80098efeu) = 0;
    S16_AT(0x80098efcu) = 0;
    counter = 0;
    do {
        Racer *racer = &racers[counter];
        racer->active = 0;
        racer->status = RACER_RUNNING;
        racer->checkpoint_lap = 0;
        racer->lap = 0;
        racer->field_1c = 0.0f;
        racer->place = -1;
        racer->pit_view = 0;
        racer->field_28 = 0;
        racer->field_78 = -1;
        racer->field_7a = 0;
        racer->impact_delay = 0;
        racer->field_7c = 0;
        racer->field_38 = 100.0f;
        racer->field_3c = 100.0f;
        racer->field_44 = race_mode != MODE_DEMO ? 65 : 100;
        racer->field_48 = 0.0f;
        racer->field_4c = 1.0f;
        racer->field_30 = 0;
        racer->field_2e = (s16)((12 - counter) * 128 + 5800);
        racer->field_32 = (s16)(func_80075C30() % 300);
        racer->field_34 = (s16)(func_80075C30() & 15);
        racer->field_80 = 200;
        racer->field_82 = 0;
        racer->pit_wanted = 0;
        racer->fuel = 100.0f;
        racer->sputter_phase = 0;
        racer->sputter_delay = 0;
        racer->fuel_warning_delay = 300;
        racer->tire_warning_delay = 300;
        counter += 1;
    } while (counter < CHANNEL_ENTRIES);
    if (race_mode == MODE_DEMO) S16_AT(0x8009873au) = 95;
    else S16_AT(0x8009873au) = race_difficulty == 0 ? 75 : 90;
}

static void add_car(s16 model) {
    const ModelDescriptor *descriptor = &model_descriptors[model];

    vehicle_of_channel[now_channel] = (s16)func_80013328(
        descriptor->field_08, 9, descriptor->category, descriptor->field_04, descriptor->field_0c, -1,
        near_x, near_y, near_z, 0, 0, 0, angle);
}

static void fit_tires(Vehicle *vehicle) {
    vehicle->tire_grip[0] = vehicle->tire_grip[1] = front_tire_new(row, race_difficulty);
    vehicle->tire_grip[2] = vehicle->tire_grip[3] = rear_tire_new(row, race_difficulty);
}

static void fit_worn_tires(Vehicle *vehicle, u32 wear) {
    vehicle->tire_grip[0] = vehicle->tire_grip[1] =
        (f32)((f64)front_tire_new(row, race_difficulty) * F64_AT(wear));
    vehicle->tire_grip[2] = vehicle->tire_grip[3] =
        (f32)((f64)rear_tire_new(row, race_difficulty) * F64_AT(wear + 8));
}

static void add_player(s16 entrant) {
    Racer *racer = &racers[now_channel];
    Vehicle *vehicle;

    row = chosen_models[entrant];
    add_car(row);
    vehicle = &vehicles[last_object];
    vehicle->channel = (s16)(entrant + 1);
    row = model_descriptors[chosen_models[entrant]].category;
    if (race_mode != MODE_DEMO) {
        racer->field_44 = 100;
        fit_tires(vehicle);
        vehicle->manual_gearbox = chosen_manual_gearbox[entrant];
    } else {
        racer->field_44 = 103;
        racer->field_38 = (f32)racer->field_44;
        racer->field_40 = 0.0f;
        fit_worn_tires(vehicle, DEMO_TIRES);
    }
    func_800670BC(entrant + 62, 0.25f, 0x4650, CENTER_PAN, 0, 500000);
}

static void add_computer_car(s16 entrant) {
    Vehicle *vehicle;

    row = computer_models[entrant];
    add_car(row);
    vehicle = &vehicles[last_object];
    vehicle->channel = (s16)(entrant + FIRST_COMPUTER_CHANNEL);
    vehicle->manual_gearbox = 0;
    row = model_descriptors[computer_models[entrant]].category;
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
    s16 slot;

    now_channel = (s16)(entrant + 1);
    slot = race_reversed == 0 ? entrant : (s16)(entrant + REVERSE_START_RECORDS);
    start = &start_records[(s16)lambo_race_grid_slot(entrant, slot)];
    if (race_reversed == 0) angle = (f32)((f64)(f32)start->heading * START_RADIANS);
    else angle = (f32)((f64)(f32)(start->heading + 180) * REVERSE_RADIANS);
    near_x = (f32)start->x;
    near_y = (f32)start->y;
    near_z = (f32)start->z;
    camera_heading[now_channel] = (s16)start->heading;
    camera_course_x[now_channel] = func_80075730(angle);
    camera_course_z[now_channel] = func_800758F0(angle);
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
    racer->grid_rank = (s16)(field_size - entrant);
    racer->rank = racer->grid_rank;
    local_x = (f32)start->x;
    local_z = (f32)start->z;
    func_80014390();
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
    last_object = (s16)func_80011F70(0, 0xc01, 13, trigger->field_02, 0, -1,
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

static void add_scenery_object(u32 model, s32 variant, u32 texture, u32 place) {
    func_80011F70(model, 0x412, 14, variant, texture, -1, SCENERY_PLACE(place, 0), SCENERY_PLACE(place, 1),
                  SCENERY_PLACE(place, 2), 0, 0, 0);
}

static void add_scenery(void) {
    if (race_circuit != 3) return;
    add_scenery_object(0x8008acc0u, 44, 0x8011f3c8u, 0);
    add_scenery_object(0x8008c0a8u, 56, 0x8008c128u, 1);
    add_scenery_object(0x8008c0c8u, 57, 0x8008c128u, 2);
    add_scenery_object(0x8008c0e8u, 58, 0x8008c128u, 3);
    add_scenery_object(0x8008c108u, 59, 0x8008c128u, 4);
}

__attribute__((section(".recomp_patch")))
void boot_pad_apply_calibration(void) {
    lambo_race_seam(RACE_SEAM_SETUP_BEGIN);
    func_80067630();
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
    start_music();
    if (television_type == 1) func_80075C60(0x8008c4a0u);
    else if (television_type == 2) func_80075C60(0x8008cd60u);
    reset_controllers();
    func_80011710();
    func_80015044();
    func_80065710();
    start_phase();
    reset_displays();
    reset_cameras();
    set_sky();
    add_track();
    reset_racers();
    fill_grid();
    add_triggers();
    add_scenery();
    func_80066F84(1, 0.5f, 0x4002, CENTER_PAN, 0);
}
