#ifndef LAMBO_GUEST_FUNCTION_NAMES_H
#define LAMBO_GUEST_FUNCTION_NAMES_H

/* The readable name of every recovered function, by the source that defines it.
 *
 * Guest source uses the names on the left. The symbols on the right are the
 * recompiler's: the mods, the host's tables, the ROM comparison tests and
 * decompilation.toml identify a function by them, so they never change.
 * A symbol's number is not the address in memory: for most of the program the
 * function runs 0xC00 lower. lamborghini.syms.toml has the address of each.
 *
 * tests/test_guest_readability.py checks that this list is complete and that no
 * guest source uses a symbol directly. A function whose purpose is unknown keeps
 * its symbol, and docs/guest-naming.md gives the reason. */

/* guest/audio_base.c */
#define set_up_memory_pool func_80076870
#define pool_allocate func_800768B0
#define read_midi_number func_80078FE8
#define read_midi_u32 func_80079468
#define read_midi_s16 func_800794B8
#define unlink_list_item func_80079890
#define link_list_item_after func_800798C0
#define drop_events_of_type func_8007FCB0
#define drop_all_events func_8007FD5C
#define post_event func_8007FDCC
#define take_next_event func_8007FEF0
#define set_up_event_queue func_8007FF7C

/* guest/audio_mixer.c */
#define stop_audio_library func_800798E4
#define start_audio_library func_8007991C
#define microseconds_to_samples func_80079A98
#define retire_voice func_80079AF0
#define free_retired_voices func_80079B28
#define return_update_record func_80079B88
#define take_update_record func_80079BA0
#define build_audio_commands func_80079BD8
#define remove_player_from_mixer func_80080690
#define clear_mixer_players func_80080880

/* guest/audio_thread.c */
#define start_audio_thread func_80067770
#define audio_thread func_80067B98
#define send_audio_frame func_80067CF0
#define check_audio_underrun func_80067F5C
#define read_cached_samples func_80067FB4
#define get_sample_reader func_80068230
#define free_unused_sample_pages func_8006828C

/* guest/audio_voices.c */
#define find_microcode_voice func_80080040
#define borrow_microcode_voice func_80080128
#define set_voice_wave func_80080270
#define set_voice_pan func_80080300
#define fade_voice_volume func_80080390
#define set_voice_pitch func_80080430
#define set_voice_echo func_800804C0
#define stop_voice func_80080560
#define return_microcode_voice func_800805E0
#define cents_to_pitch_ratio func_80080730
#define start_voice func_80080780
#define set_voice_priority func_80080870

/* guest/best_races.c */
#define finish_name_entry_button func_800400EC
#define enter_best_championship_time func_800401F0
#define finish_standings_button func_80041538

/* guest/boot_threads.c */
#define load_from_rom func_80008E08
#define empty_scheduler_messages func_8000A520
#define controller_thread func_8000A5FC

/* guest/car_contact.c */
#define resolve_car_contacts func_800657CC

/* guest/car_effects.c */
#define show_pressed_brake_part func_80029DCC
#define show_released_brake_part func_8002A070
#define update_car_shadows func_8002807C
#define fit_shadow_to_ground func_80014D50

/* guest/car_pose.c */
#define turn_point_with_car func_80037780
#define pose_car_on_ground func_80037BC0

/* guest/car_sounds.c */
#define reset_player_tire_sounds func_800256C0
#define update_player_tire_sounds func_80025834

/* guest/circuit_menu.c */
#define previous_circuit_button func_8003E998
#define next_circuit_button func_8003EA34
#define draw_circuit_map func_80044E2C

/* guest/cloth.c */
#define draw_waving_cloth func_80045BDC

/* guest/contact_angles.c */
#define division_remainder func_80064EEC
#define absolute_value func_80064F64
#define direction_angle func_80064FA8
#define arc_tangent_small func_800651BC
#define arc_tangent_large func_800652D0
#define arc_tangent_medium func_80065344
#define tangent_of func_800653C0
#define arc_cosine_of func_80065408
#define arc_sine_of func_8006550C
#define double_factorial func_800655FC
#define copy_sign func_80065678

/* guest/contact_group.c */
#define keep_velocity_of_unparted_cars func_8005ED04
#define place_in_group func_8005FF48
#define mark_parting_cars func_8005FF9C
#define walk_parting_cars func_8006002C
#define fill_held_group_matrix func_80062CFC
#define fill_held_group_values_z func_80062E9C
#define fill_held_group_values_x func_800632C8
#define fill_group_matrix func_800636F4
#define fill_group_values_z func_80063810
#define fill_group_values_x func_80063950
#define find_holding_contact func_80063AE8
#define solve_equations func_80064294
#define matrix_determinant func_800644A0

/* guest/contact_response.c */
#define start_hit_turn func_8005EBF4
#define cars_approach func_8005EEA0
#define hit_side_direction func_8005F12C
#define find_hit_spin func_8005F524
#define solve_pair_velocities func_80062854
#define turning_point_velocity func_80062B04
#define split_along_heading func_80062C34
#define set_car_exit_velocity func_80063A60
#define move_car_along func_80063D58

/* guest/contact_search.c */
#define solve_contacts func_8005E660
#define turn_car_to_course func_8005E86C
#define leading_end_heading func_8005F81C
#define mark_group_contacts func_8005F874
#define walk_linked_contacts func_8005F8D0
#define list_group_cars func_8005FABC
#define walk_group_cars func_8005FB34
#define find_overlapping_cars func_80060464
#define cars_overlap func_80064980
#define clear_contacts func_80065710

/* guest/contact_solver.c */
#define solve_car_contacts func_80060DE4

/* guest/contact_vectors.c */
#define vector_difference func_80063DF8
#define vector_sum func_80063E68
#define vector_difference_in_memory func_80063ED8
#define cross_product func_80063F3C
#define dot_product func_8006406C
#define build_vector func_80064104
#define copy_vector func_80064128
#define store_vector func_80064150
#define normalize_vector func_80064184
#define vector_length func_8006424C
#define farthest_corner_distance func_80064DE0

/* guest/device_managers.c */
#define start_cartridge_thread func_800740E0
#define physical_address_of func_80079950
#define create_cartridge_bus_queue func_8007E490
#define start_video_thread func_8007ED10
#define video_thread func_8007EE98
#define shown_frame_buffer func_8007F200
#define next_frame_buffer func_8007F240
#define set_next_frame_buffer func_8007F280
#define reset_clock_and_timers func_80086110
#define shown_video_state func_80086510

/* guest/effect_stops.c */
#define stop_effects_and_leave_race func_80008E90
#define stop_race_effects func_80008ECC
#define stop_used_race_sounds func_80009008

/* guest/engine_update.c */
#define update_engine func_8002622C

/* guest/field_roster.c */
#define choose_computer_cars func_8000637C

/* guest/finish_banner.c */
#define draw_finish_banner func_80059C2C

/* guest/float_math.c */
#define square_root func_80075720
#define sine_of func_80075730
#define cosine_of func_800758F0
#define random_number func_80075C30
#define make_unit_vector func_8007FC20

/* guest/game_flow.c */
#define run_race_frame func_800030F8

/* guest/game_states.c */
#define run_game_state func_800028D0

/* guest/hud_dispatch.c */
#define draw_race_hud func_80050860

/* guest/lap_times.c */
#define complete_lap func_8002A228

/* guest/large_font.c */
#define draw_large_text func_8004C070

/* guest/matrix_math.c */
#define make_turn_matrices func_80073A34
#define make_scale_matrix_f func_80075190
#define make_scale_matrix func_800751E4
#define make_move_matrix_f func_80075230
#define make_move_matrix func_80075278
#define make_perspective_matrix_f func_800752D0
#define make_perspective_matrix func_80075500
#define make_parallel_view_matrix_f func_80075560
#define make_parallel_view_matrix func_800756B4
#define make_turn_matrix_f func_80075E90
#define make_turn_matrix func_80076024
#define make_view_matrix_f func_80076080
#define make_view_matrix func_80076338
#define make_lit_view_matrix_f func_800763B0
#define make_lit_view_matrix func_800767F0
#define matrix_to_fixed func_8007F830
#define make_identity_matrix_f func_8007F930
#define make_identity_matrix func_8007F9B8
#define matrix_from_fixed func_8007F9E8

/* guest/menu_buttons.c */
#define unused_menu_button func_8003E680
#define toggle_setting_button func_8003E698
#define one_player_button func_8003E6D0
#define two_players_button func_8003E704
#define three_players_button func_8003E738
#define four_players_button func_8003E778
#define options_button func_8003E7B8
#define records_button func_8003E7E0
#define arcade_button func_8003E874
#define single_race_button func_8003E8A8
#define championship_button func_8003E8DC
#define time_trial_button func_8003E910
#define start_car_selection func_8003E940
#define more_laps_button func_8003EAD0
#define fewer_laps_button func_8003EB1C
#define first_arcade_circuit_button func_8003EB68
#define second_arcade_circuit_button func_8003EB98
#define next_round_button func_8003EBCC
#define previous_round_button func_8003EC1C
#define next_round_circuit_button func_8003EC58
#define previous_round_circuit_button func_8003ECD4
#define more_round_laps_button func_8003ED50
#define fewer_round_laps_button func_8003EDD0
#define round_pit_stops_button func_8003EE50
#define round_direction_button func_8003EE90
#define add_round_button func_8003EED0
#define remove_round_button func_8003F138
#define set_default_championship func_8003F304
#define open_car_selection_button func_8003F3DC
#define back_button func_8003F6CC
#define open_game_options_button func_8003F778
#define open_sound_options_button func_8003F7A0
#define open_controller_options_button func_8003F7C8
#define leave_records_button func_8003F7F0
#define save_records_button func_8003F8A4
#define previous_record_page_button func_8003F944
#define next_record_page_button func_8003F9DC
#define music_volume_up_button func_8003FA78
#define music_volume_down_button func_8003FB34
#define effect_volume_up_button func_8003FBE4
#define effect_volume_down_button func_8003FC50
#define control_scheme_button func_8003FCB0
#define steering_mode_button func_8003FD40
#define previous_controller_button func_8003FD74
#define next_controller_button func_8003FE98
#define name_space_button func_8003FFC0
#define name_rub_out_button func_80040048
#define continue_after_race_button func_800414C0
#define time_trial_results_button func_8004177C
#define championship_results_button func_800419E0
#define results_to_menu_button func_80041BB4
#define results_save_and_leave_button func_80041BE4

/* guest/menu_flag.c */
#define draw_menu_background func_8004384C

/* guest/menu_fonts.c */
#define draw_chrome_text func_8004CCB4
#define draw_small_text func_8004D468
#define draw_plate_text func_8004D734
#define write_number func_8004DB08

/* guest/menu_input.c */
#define handle_menu_input func_800427D4

/* guest/menu_items.c */
#define draw_menu_items func_80042270

/* guest/menu_panel.c */
#define draw_menu_panel func_800486D8
#define draw_plain_area func_80049024
#define draw_sunken_area func_80049894
#define draw_menu_button func_8004A25C
#define draw_name_cursor func_8004A9B8
#define draw_menu_value func_8004AC90
#define draw_menu_arrow func_8004AFD8

/* guest/menu_scene.c */
#define set_up_menu_scene func_800389A4

/* guest/menu_screens.c */
#define draw_menu_screens func_80038D6C

/* guest/menu_setup.c */
#define set_up_menu_screen func_8003CD84

/* guest/minimap.c */
#define draw_minimap func_80054FFC

/* guest/music_player.c */
#define start_audio func_80066C10
#define load_effect_bank func_80066D48
#define set_sound_echo func_80067328
#define sound_in_use func_80067428
#define load_song func_800674C0
#define unload_music func_80067630
#define start_music func_80067658
#define stop_music func_800676B4
#define set_music_volume func_80067720

/* guest/object_lists.c */
#define reset_scene_pools func_80011710
#define remove_object func_80011ADC
#define insert_part func_80012E7C
#define remove_part func_800131A8
#define spawn_car func_80013328

/* guest/object_spawn.c */
#define spawn_object func_80011F70

/* guest/os/audio_device.c */
#define audio_queue_full func_80080950

/* guest/os/audio_player.c */
#define song_state func_80079720
#define add_player_to_mixer func_8007FFF0

/* guest/os/caches.s */
#define write_back_data_cache func_80075A60
#define drop_data_cache func_80075CD0
#define drop_code_cache func_8007DC40
#define empty_data_cache func_8007F2D0

/* guest/os/cartridge.c */
#define read_rom_word func_8007DD20
#define describe_rom func_8007E2A0
#define describe_disk_drive func_8007E390
#define take_cartridge_bus func_8007E4E0
#define give_back_cartridge_bus func_8007E524
#define start_rom_transfer func_8007E570
#define start_device_transfer func_8007E650
#define cartridge_thread func_8007E880
#define send_urgent_message func_8007FAA0
#define cartridge_request_queue func_8007FBF0
#define block_interrupt_sources func_80085F70
#define write_device_word func_80085FD0
#define read_device_word func_80086020
#define allow_interrupt_sources func_80086070
#define let_other_threads_run func_800860C0

/* guest/os/disk_interrupt.c */
#define handle_disk_interrupt func_80085290
#define stop_disk_transfer func_80085934
#define post_disk_transfer_end func_80085A1C

/* guest/os/exceptions.s */
#define handle_exception func_8007D330
#define give_up_processor func_8007D95C
#define add_thread_to_list func_8007DA5C
#define take_first_thread func_8007DAA4
#define run_first_ready_thread func_8007DAB4

/* guest/os/graphics_task.c */
#define copy_task_with_physical_addresses func_8007F300
#define start_rdp_list func_8007F5F0
#define read_rsp_status func_80086530
#define write_rsp_status func_80086850
#define set_rsp_program_counter func_80086860
#define start_rsp_transfer func_800868A0
#define rsp_transfer_busy func_80086930
#define rdp_transfer_busy func_80086960

/* guest/os/interrupts.s */
#define disable_interrupts func_8007E0E0
#define restore_interrupts func_8007E100

/* guest/os/memory_blocks.s */
#define clear_memory func_8007E040
#define copy_memory func_80086540

/* guest/os/processor.s */
#define read_status_register func_8007D270
#define swap_float_control func_8007D280
#define read_cycle_counter func_80086520
#define set_timer_compare func_80087680

/* guest/os/rumble.c */
#define start_rumble_motor func_8006A7A0
#define stop_rumble_motor func_8006A82C
#define request_rumble func_8006A8B4
#define pulse_rumble_motors func_8006A910

/* guest/os/serial_registers.c */
#define read_serial_word func_8007D290
#define write_serial_word func_8007D2E0
#define serial_bus_busy func_80085260

/* guest/os/serial_transfer.c */
#define rumble_motor_off func_8007AB10
#define rumble_motor_on func_8007AC78
#define start_serial_transfer func_8007F780

/* guest/os/threads.c */
#define remove_thread_from_list func_8007E260
#define destroy_thread func_80085B10

/* guest/os/timers.c */
#define handle_timer_interrupt func_8008619C
#define set_timer_wait func_80086314
#define insert_timer func_80086388

/* guest/os/tlb.s */
#define write_translation_entry func_80074F90
#define write_translation_entry_31 func_8007DCC0
#define translate_mapped_address func_80080890

/* guest/os/video.c */
#define show_next_frame func_80085C10

/* guest/pace_control.c */
#define update_pace_control func_80009158

/* guest/pad_reading.c */
#define start_reading_controllers func_80074D30
#define unpack_controller_replies func_80074DF4
#define pack_controller_requests func_80074E9C

/* guest/pak_blocks.c */
#define stage_motor_request func_8007ADE4
#define open_rumble_pak func_8007AF60
#define switch_pak_bank func_80083EFC
#define read_pak_block func_80083F70
#define stage_pak_read func_8008418C
#define pak_address_checksum func_80084D60
#define pak_data_checksum func_80084E10
#define write_pak_block func_80084EE0
#define stage_pak_write func_800850E4

/* guest/pak_files.c */
#define scan_paks func_80069710
#define repair_pak func_80069E7C
#define format_pak func_80069ED8
#define ascii_to_pak_characters func_80069F44
#define pak_characters_to_ascii func_8006A05C
#define find_pak_note func_8006A0D4
#define save_pak_file func_8006A22C
#define load_pak_file func_8006A4BC
#define delete_pak_note func_8006A684

/* guest/pak_menu.c */
#define leave_note_list_button func_8004EC98
#define next_pak_button func_8004ED64
#define remove_note_button func_8004EE54
#define note_list_up_button func_8004EE90
#define note_list_down_button func_8004EEC8
#define pak_question_yes_button func_8004EF0C
#define pak_question_no_button func_8004F5F0
#define find_save_file func_8004FBDC
#define find_controller_pak func_8004FE54
#define save_records_and_leave func_80050274
#define save_file_checksum func_800506C8
#define check_loaded_save_file func_80050778

/* guest/pak_notes.c */
#define read_pak_label func_8007B130
#define count_pak_notes func_8007B1F0
#define pak_free_space func_8007B340
#define read_note_state func_8007B490
#define search_pak_note func_8007BDE0
#define create_pak_note func_8007BFA0
#define allocate_pak_pages func_8007C424
#define clear_pak_page func_8007C688
#define next_note_page func_8007C750
#define transfer_pak_note func_8007C84C
#define remove_pak_note func_8007CC50
#define release_page_chain func_8007CF30
#define sum_pak_page func_8007D168

/* guest/pak_screens.c */
#define set_up_pak_screens func_8004DCC0
#define draw_pak_screens func_8004DDE8

/* guest/pak_volume.c */
#define open_controller_pak func_8007A8A0
#define repair_controller_pak func_8007B780
#define format_controller_pak func_8007B9E0
#define byte_sum func_80083210
#define identity_checksums func_8008326C
#define rebuild_pak_identity func_800832D4
#define repair_identity_from_copy func_800836EC
#define load_pak_identity func_80083884
#define check_pak_changed func_80083AE0
#define transfer_page_table func_80083BDC
#define check_pak_file_system func_80084300
#define list_bank_links func_800849C4
#define count_page_references func_80084B78

/* guest/pit_crew.c */
#define draw_pit_figure func_80071A10

/* guest/pit_entry.c */
#define start_pit_stop func_8006AB20

/* guest/pit_gauges.c */
#define draw_pit_tire_gauge func_8006EC64
#define draw_pit_fuel_gauge func_8006FC68
#define draw_pit_gauges func_800717E0

/* guest/pit_scene.c */
#define draw_pit_refuelling func_8006CA74
#define draw_pit_front_crew func_8006CEC8
#define draw_pit_rear_crew func_8006DA84
#define draw_pit_third_man func_8006E630
#define draw_pit_fourth_man func_8006E968
#define draw_pit_car_lift func_80070FF8
#define place_pit_scene func_80071148
#define draw_pit_stop_frame func_800716B8
#define multiply_fixed_matrices func_80072EF8

/* guest/pit_sounds.c */
#define step_unused_pit_camera func_8006ABD8
#define unused_pull_away_pitch func_8006AE7C
#define play_pit_mistake_sound func_8006B320

/* guest/pit_stop.c */
#define handle_pit_stop func_8006B470

/* guest/pit_wheels.c */
#define draw_pit_station_2 func_8006D6C0
#define draw_pit_station_1 func_8006D8A4
#define draw_pit_station_3 func_8006E26C
#define draw_pit_station_4 func_8006E450
#define start_pit_display func_80070E48

/* guest/plane_geometry.c */
#define inside_triangle_edge func_80014AC0
#define direction_degrees func_80037F5C

/* guest/puff_scripts.c */
#define start_puff func_800139DC
#define free_puff func_80013F88
#define update_puff_lists func_80031960
#define update_puff_list func_80031998

/* guest/race_ai.c */
#define drive_computer_car func_8002D37C

/* guest/race_camera.c */
#define update_race_camera func_80032450

/* guest/race_readouts.c */
#define draw_place_readout func_800583B8
#define draw_speed_readout func_80058614
#define draw_gear_readout func_80058770

/* guest/race_setup.c */
#define set_up_race boot_pad_apply_calibration

/* guest/race_signs.c */
#define draw_chrome_lap_counter func_80058464
#define draw_small_lap_counter func_80058530
#define draw_curve_arrow func_80058C48
#define draw_pit_lane_sign func_80059564

/* guest/record_times.c */
#define enter_best_race_time func_80040868
#define draw_player_results func_80041C14
#define draw_victory_code func_80041E04
#define write_time_text func_8005464C
#define total_race_time func_8005482C
#define total_championship_time func_80054BCC

/* guest/rev_counter.c */
#define draw_rev_counter func_80056318

/* guest/route_progress.c */
#define update_waypoint_progress func_80028250

/* guest/scene_builder.c */
#define draw_scene func_8000A6C0

/* guest/serial_ports.c */
#define start_serial_ports func_8007A170
#define read_first_port_answers func_8007A368
#define pack_first_port_requests func_8007A438
#define find_port_accessories func_8007A530
#define pack_accessory_requests func_8007A6D0
#define read_accessory_answers func_8007A7CC
#define create_serial_lock func_8007F6C0
#define take_serial_lock func_8007F710
#define release_serial_lock func_8007F754
#define port_accessory_status func_80083100

/* guest/skid_mark_ring.c */
#define empty_skid_trails func_80015044
#define take_skid_piece func_80015E90
#define start_skid_piece func_800161AC

/* guest/skid_marks.c */
#define update_skid_marks func_800152BC
#define draw_skid_marks func_800165FC

/* guest/sky.c */
#define draw_sky func_800102D8

/* guest/smoke.c */
#define draw_smoke func_8000F068

/* guest/song_data.c */
#define relocate_instrument func_80077030
#define relocate_song_file func_80077228
#define mark_track_place func_80078FA0
#define go_to_track_place func_80078FBC
#define track_ticks func_80078FD8
#define read_track_event func_80079034
#define find_track_time func_800791B8
#define seconds_to_ticks func_800792D8
#define ticks_to_seconds func_800793BC
#define ticks_to_next_event func_80079410
#define open_midi_track func_800794E8

/* guest/song_player.c */
#define set_channel_instrument func_80077660
#define reset_channel func_800776B4
#define set_up_channels_for_bank func_80077734
#define volume_change_time_left func_800777F0
#define note_volume func_80077814
#define release_note func_8007789C
#define check_note_end func_800779C8
#define free_note func_80077A70
#define post_next_track_event func_80077AE0
#define apply_tempo_event func_80077BBC
#define note_pan func_80077C34
#define find_key_note func_80077C7C
#define take_free_note func_80077CF0
#define find_key_sound func_80077D60
#define handle_midi_message func_80077E5C
#define run_song_player func_8007867C
#define end_note_wobbles func_80078CA0
#define reset_channels func_80078DA4
#define set_up_song_player func_80078E14
#define set_song_loop func_800795C0
#define set_song_track func_80079600
#define set_song_bank func_80079640
#define set_song_volume func_80079680
#define play_song func_800796C0
#define stop_song func_800796F0

/* guest/sound_effects.c */
#define play_sound func_80066F84
#define play_sound_later func_800670BC
#define change_sound func_800671F8
#define stop_sound func_800673A0
#define shut_down_sounds func_80066EB4

/* guest/sound_player.c */
#define drop_sound_events func_80076910
#define run_effect_player func_8007699C
#define set_up_effect_player func_80076EE4
#define relocate_bank_file func_80077124
#define prepare_sound func_80077270
#define free_sound func_80077310
#define remove_effect_player func_80077360
#define select_player_sound func_80077390
#define selected_sound_state func_800773B0
#define set_selected_pitch func_800773D0
#define set_selected_echo func_80077430
#define set_selected_pan func_80077490
#define set_selected_volume func_800774F0
#define play_selected_sound func_80077550
#define play_selected_sound_later func_800775C0
#define stop_selected_sound func_80077610

/* guest/sun_flare.c */
#define draw_lens_flare func_80036854

/* guest/synth_effects.c */
#define set_low_pass_filter func_80080C40
#define set_up_effect func_80080CE0
#define advance_chorus func_80086A30
#define run_low_pass_filter func_80086AD8
#define save_to_delay_line func_80086B90
#define load_from_delay_line func_80086D18
#define load_delay_tap func_80086EA4
#define change_effect_setting func_800870C8
#define set_effect_source func_80087324
#define run_effect func_8008733C

/* guest/synth_envelope.c */
#define set_up_envelope func_80080B9C
#define scale_by_power_of_two func_80082160
#define split_fraction_exponent func_80082188
#define change_envelope_setting func_80082274
#define volume_ramp_rate_entry func_80082354
#define mix_voice_part_entry func_80082524
#define ramp_volume_after_entry func_800827BC
#define run_envelope func_8008286C

/* guest/synth_setup.c */
#define set_up_synthesizer func_80079E70
#define add_effect func_80081120

/* guest/synth_voices.c */
#define set_up_output func_80080980
#define set_up_echo_mixer func_800809C4
#define set_up_voice_mixer func_80080A18
#define set_up_resampler func_80080A6C
#define set_up_sample_reader func_80080AF4
#define change_echo_mixer_setting func_800811C0
#define run_echo_mixer func_800811F0
#define change_sample_reader_setting func_80081310
#define run_plain_sample_reader func_800814E4
#define decode_sample_frames_entry func_80081890
#define run_packed_sample_reader func_800819BC
#define change_resampler_setting func_80081E60
#define run_resampler func_80081F4C
#define change_voice_mixer_setting func_80082DC0
#define run_voice_mixer func_80082DF0
#define change_output_setting func_80082ED0
#define run_output func_80082F04
#define copy_bytes func_80086990
#define set_up_stage func_80086A10

/* guest/task_scheduler.c */
#define graphics_task_may_start func_80074380
#define start_picked_tasks_entry func_800743D0
#define pick_next_tasks func_80074470
#define finish_task_entry func_80074654
#define scheduler_retrace_entry func_80074704
#define scheduler_thread func_80074884
#define scheduler_task_queue func_80074AB0
#define remove_scheduler_client func_80074AB8
#define add_scheduler_client func_80074B40
#define start_scheduler func_80074B90

/* guest/task_submit.c */
#define submit_graphics_task func_80006018

/* guest/title_screens.c */
#define begin_flat_screen func_80038110
#define change_screen func_800383A8
#define set_menu_picture_format func_80038498
#define set_up_logo_screen func_80038520
#define draw_logo_screen func_80038598
#define set_up_license_screen func_80038794
#define draw_license_screen func_80038818
#define set_up_main_menu func_80038BD8
#define set_up_race_results func_80038C88
#define set_up_championship_statistics func_80038CD4
#define set_up_split_results func_80038D20
#define draw_picture_in_pieces func_800454DC

/* guest/track_ground.c */
#define ground_brightness func_80010ED4
#define track_sector func_80014100
#define find_ground_height func_80014390
#define find_wall func_8005A7B0

/* guest/track_triggers.c */
#define handle_track_trigger func_8002AE94

/* guest/unpack.c */
#define unpack_asset func_80068390

/* guest/vehicle_motion.c */
#define move_vehicle func_800170C4

/* guest/vehicle_physics.c */
#define update_vehicle_physics func_8001EC1C

/* guest/vehicle_select.c */
#define previous_car_button func_8003F40C
#define next_car_button func_8003F56C

/* guest/vehicle_update.c */
#define update_vehicles func_80019D20

/* guest/video_clock.c */
#define blank_picture func_80073DD0
#define set_video_mode func_80075C60
#define read_clock func_80082F90

/* guest/wall_collision.c */
#define collide_with_walls func_8005AC84

/* guest/wide_integers.c */
#define shift_right_logical_64 func_8007DD80
#define remainder_64 func_8007DDAC
#define quotient_64 func_8007DDE8
#define shift_left_64 func_8007DE24
#define remainder_64_copy func_8007DE50
#define signed_quotient_64 func_8007DE8C
#define product_64 func_8007DEE8
#define divide_64_by_short func_8007DF18
#define signed_modulo_64 func_8007DF78
#define shift_right_arithmetic_64 func_8007E014

#endif
