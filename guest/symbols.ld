/* N64Recomp's reserved manual host-call range. */
lambo_get_automatic_pit_stops = 0x8F000000;
lambo_get_extra_vehicles = 0x8F000004;

/* USA vehicle-selection state; descriptors are loaded from ROM 0xAEE80. */
selection_descriptors = 0x8013D490;

/* USA menu input state and setting query. */
lambo_get_menu_stick_sensitivity = 0x8F000008;
menu_state = 0x80098560;
menu_pads = 0x800A39E0;
menu_back_enabled = 0x80089A94;
menu_velocity_x = 0x8009873E;
menu_velocity_y = 0x80098760;
menu_names = 0x800A4819;
menu_screen_items = 0x801EB320;
menu_words = 0x801E9FB0;
menu_options_logo = 0x801EBBC0;
lambo_vehicle_input = 0x8F00000C;
lambo_vehicle_observe = 0x8F000010;
lambo_ai_maneuver_cap_query = 0x8F000014;

/* Scene builder host seams; docs/scene-builder-source.md. */
lambo_scene_begin = 0x8F000018;
lambo_scene_end = 0x8F00001C;
lambo_scene_object_begin = 0x8F000020;
lambo_scene_object_end = 0x8F000024;
lambo_scene_object_distance = 0x8F000028;
/* 0x8F00002C is retired: it was lambo_scene_visibility_begin. */
lambo_scene_road = 0x8F000030;
lambo_scene_scenery = 0x8F000034;
lambo_scene_row_entry = 0x8F000038;
lambo_scene_row_more = 0x8F00003C;
lambo_scene_row_residual = 0x8F000040;
lambo_scene_near_row = 0x8F000044;
lambo_scene_drawn_slot = 0x8F000048;
lambo_scene_spray = 0x8F00004C;

/* 2D dispatcher host seams; docs/hud-dispatch-source.md. */
lambo_hud_anchor = 0x8F000050;
lambo_hud_blue_bar_removed = 0x8F000054;

/* Race frame state machine host seams; docs/game-flow-source.md. */
lambo_flow_seam = 0x8F000058;
lambo_flow_view_fov = 0x8F000164;
lambo_flow_sky_visible = 0x8F000060;

/* Native option screens; docs/native-options-menu.md. */
lambo_option_value = 0x8F000064;
lambo_option_available = 0x8F000068;
lambo_option_step = 0x8F00006C;

/* Race setup and race camera host seams; docs/race-core-source.md. */
lambo_race_seam = 0x8F000070;
lambo_race_camera_distance = 0x8F000074;
lambo_race_camera_height = 0x8F000078;
lambo_race_grid_slot = 0x8F00007C;
lambo_race_roster = 0x8F000080;

/* Graphics task and player name host seams; docs/race-helpers-source.md. */
lambo_task_publish = 0x8F000084;
lambo_name_save = 0x8F000088;
lambo_name_restore = 0x8F00008C;
/* The runtime's register adapter; its plain name is a native function. */
osSendMesg_recomp = 0x8F000090;
lambo_get_reverse_tracks = 0x8F000094;
lambo_name_seed = 0x8F000098;
lambo_emitter_begin = 0x8F00009C;
lambo_emitter_end = 0x8F0000A0;
lambo_get_map_percent = 0x8F0000A4;
lambo_get_digit_texture = 0x8F0000A8;
lambo_is_sun_hidden = 0x8F0000AC;

/* Game update host seams; docs/game-states-source.md. */
lambo_frame_begin = 0x8F0000B0;
lambo_car_card = 0x8F0000B4;
lambo_frame_end = 0x8F0000B8;

/* Main game thread host seams and runtime adapters; docs/game-states-source.md. */
lambo_mod_boot = 0x8F0000BC;
lambo_pads_read = 0x8F0000C0;
lambo_main_loop_wait = 0x8F0000C4;
lambo_is_countdown_frozen = 0x8F0000C8;
lambo_is_race_clock_frozen = 0x8F0000CC;
osCreateMesgQueue_recomp = 0x8F0000D0;
osCreateThread_recomp = 0x8F0000D4;
osStartThread_recomp = 0x8F0000D8;
osSetEventMesg_recomp = 0x8F0000DC;
osRecvMesg_recomp = 0x8F0000E0;

/* Engine sound host seams; docs/engine-audio.md. */
lambo_engine_sound = 0x8F0000E4;
lambo_engine_sound_reset = 0x8F0000E8;

/* Imported courses in the circuit selector; docs/race-helpers-source.md. */
lambo_course_step = 0x8F0000EC;
lambo_wdc_draw_name = 0x8F0000F0;
/* The console library functions that the runtime supplies, for the recovered
 * library and boot code. */
__osInitialize_common_recomp = 0x8F0000F4;
osSetThreadPri_recomp = 0x8F0000F8;
osPiStartDma_recomp = 0x8F0000FC;
osSetIntMask_recomp = 0x8F000100;
osGetThreadPri_recomp = 0x8F000104;
osViSetEvent_recomp = 0x8F000108;
__osViInit_recomp = 0x8F00010C;
osSpTaskLoad_recomp = 0x8F000110;
osSpTaskStartGo_recomp = 0x8F000114;
osSpTaskYield_recomp = 0x8F000118;
osSpTaskYielded_recomp = 0x8F00011C;
osAiSetFrequency_recomp = 0x8F000120;
osAiSetNextBuffer_recomp = 0x8F000124;
osAiGetLength_recomp = 0x8F000128;
osSetTimer_recomp = 0x8F00012C;

/* Added later; docs/guest-host-seams.md lists every seam. */
lambo_scene_cone = 0x8F000130;
lambo_launch_option = 0x8F000134;
lambo_frame_run = 0x8F000138;
lambo_scene_radius = 0x8F00013C;
/* Physics rate, tuning and telemetry. */
lambo_physics_option = 0x8F000140;
lambo_physics_wheel = 0x8F000144;
lambo_physics_wall = 0x8F000148;
lambo_physics_publish = 0x8F00014C;
lambo_get_tire_display = 0x8F000150;

/* Player camera control; docs/race-camera-source.md. */
lambo_race_camera_view = 0x8F000154;
lambo_race_camera_orbit = 0x8F000158;

/* The sun in the port's own sky; docs/sky-panorama.md. */
lambo_get_sun_line = 0x8F00015C;

/* The brake lamp's own matrix group; docs/interpolation.md. */
lambo_scene_lamp_begin = 0x8F000160;

/* The host's own smoke, sparks and tire marks; docs/modern-effects.md. */
lambo_original_effects = 0x8F000168;
lambo_wall_touch = 0x8F00016C;

/* Arcade checkpoint bonus; docs/native-options-menu.md. */
lambo_arcade_checkpoint_bonus = 0x8F000170;

/* Skip the copyright screen; docs/game-states-source.md. */
lambo_skip_copyright_screen = 0x8F000174;

/* Automatic Controller Pak record flow; docs/save-code-source.md. */
lambo_is_pak_automatic = 0x8F000178;

/* Who draws the race's 2D layer; docs/hud-dispatch-source.md. */
lambo_hud_style = 0x8F00017C;

/* Computer drivers in the rain; docs/weather.md. */
lambo_ai_turn_speed = 0x8F000180;
lambo_ai_mistake_ticks = 0x8F000184;
lambo_music = 0x8F000188;
lambo_music_refresh = 0x8F00018C;
lambo_quick_restart = 0x8F000190;
lambo_showroom = 0x8F000194;
lambo_mirror_shown = 0x8F000198;
/* Computer drivers and the grid; docs/rivals.md. */
lambo_rival_option = 0x8F00019C;
lambo_race_grid_place = 0x8F0001A0;
/* Mirrored races and the records of every course; docs/race-modes.md. */
lambo_is_mirrored = 0x8F0001A4;
lambo_lap_record = 0x8F0001A8;
lambo_lap_done = 0x8F0001AC;
lambo_car_paint = 0x8F0001B0;
/* The car to drive against; docs/ghosts-and-replay.md. */
lambo_ghost = 0x8F0001B4;
lambo_watch = 0x8F0001B8;
/* Ticks between two retraces; docs/native-tick-rate.md. */
lambo_half_retrace = 0x8F0001BC;
