/* USA symbols consumed by the pit source patch. Racer/body tables use the
 * port's expanded-field layout; all other symbols retain their ROM layout. */
pit_stage_index = 0x8020FBC8;
pit_stage_order = 0x8020FBC0;
pit_entry_pending = 0x8020FBCC;
pit_turning = 0x8020FBD8;
pit_fuel = 0x8020FCA4;
pit_pressure = 0x8020FC9C;
pit_pressure_limit = 0x80229CA8;
pit_spill_ticks = 0x80229CB0;
pit_turns = 0x8020FBA0;
pit_previous_turns = 0x8020FBA8;
pit_direction_index = 0x8020FBB0;
pit_directions = 0x8020FB90;
pit_turn_start = 0x80229C78;
game_tick = 0x800A2D00;
pit_sound = 0x80229C80;
pit_tyres_fitted = 0x8020FB38;
pit_tyre_parts = 0x8020FC1C;
pit_animation_a = 0x801FBCF4;
pit_animation_b = 0x801FDE24;
pit_exit_animation = 0x80207158;
pit_model_a = 0x801FB5A4;
pit_model_b = 0x801FD794;
pit_pressed_buttons = 0x800A3A00;
pit_consumed_buttons = 0x800A39F8;
pit_control_scheme = 0x800A3A10;
current_channel = 0x800CE6AA;
race_difficulty = 0x800CE79C;
current_vehicle = 0x8009869C;
pit_scratch = 0x80098830;
current_category = 0x800986E8;
racer_bodies = 0x80901100;
vehicles = 0x80910000;
racers = 0x80902000;
pit_delivery_fraction = 0x800CE790;
pit_front_tyre_values = 0x8013E290;
pit_rear_tyre_values = 0x8013E2D0;

/* N64Recomp's reserved manual host-call range. */
lambo_get_automatic_pit_stops = 0x8F000000;
lambo_get_extra_vehicles = 0x8F000004;

/* USA vehicle-selection state; descriptors are loaded from ROM 0xAEE80. */
selection_player = 0x800CE6A6;
selection_models = 0x800CE7E8;
selection_availability = 0x800985C0;
selection_descriptors = 0x8013D490;

/* USA menu input state and setting query. */
lambo_get_menu_stick_sensitivity = 0x8F000008;
menu_state = 0x80098560;
menu_pads = 0x800A39E0;
menu_pressed = 0x800A3A00;
menu_consumed = 0x800A39F8;
menu_repeat = 0x800A3A08;
menu_back_enabled = 0x80089A94;
menu_selected_player = 0x800CE6A6;
menu_default_port = 0x800A39DA;
menu_velocity_x = 0x8009873E;
menu_velocity_y = 0x80098760;
menu_transition_busy = 0x800A2D08;
menu_game_state = 0x800CE6AC;
menu_names = 0x800A4819;
menu_button_scratch = 0x80098830;
menu_gfx = 0x800A39CC;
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
lambo_scene_visibility_begin = 0x8F00002C;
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
lambo_flow_fov = 0x8F00005C;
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
