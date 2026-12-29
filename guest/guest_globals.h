#ifndef LAMBO_GUEST_GLOBALS_H
#define LAMBO_GUEST_GLOBALS_H

#include "race_records.h"
#include "host_lifecycle.h"
#include "host_presentation.h"
#include "host_settings.h"

/* USA globals and services that more than one guest source uses. Each address
 * has one name, and it is bound here only: tests/test_guest_globals.py fails on
 * a second binding. A global that one source uses stays in that source, and an
 * unknown one keeps its address as its name, D_XXXXXXXX. The addresses are USA
 * addresses; the Japanese cartridge has its own table, docs/japanese-rom.md. */

/* Race tables in the port's expanded race-field storage (docs/race-fields.md).
 * scripts/race_field_patches.py moves every ROM access to the same addresses, and
 * src/lambo_race_field.h has the bounds for the host. */
#define RACE_FIELD_BASE 0x80900000u
#define RACE_FIELD_END 0x80924000u
#define CHANNEL_VEHICLES 0x80901100u    /* 0x800CE818; s16 per channel */
#define RACER_TABLE 0x80902000u         /* 0x800A5EE8; Racer per channel */
#define RACER_SLOTS 17                  /* channel 0 is unused */
#define VEHICLE_TABLE 0x80910000u       /* 0x800B69A8; Vehicle */
#define VEHICLE_SLOTS 64
#define PART_TABLE 0x80918000u          /* 0x800B8910; Part */
#define PART_SLOTS 128
#define MATRIX_BLOCK_TABLE 0x80920000u  /* 32 blocks of 0x200 bytes */
_Static_assert(CHANNEL_VEHICLES > RACE_FIELD_BASE, "camera arrays come first");
_Static_assert(CHANNEL_VEHICLES + 2 * RACER_SLOTS <= RACER_TABLE, "channel map ends before the racers");
_Static_assert(RACER_TABLE + RACER_SLOTS * sizeof(Racer) <= VEHICLE_TABLE, "racers end before the vehicles");
_Static_assert(VEHICLE_TABLE + VEHICLE_SLOTS * sizeof(Vehicle) <= PART_TABLE, "vehicles end before the parts");
_Static_assert(PART_TABLE + PART_SLOTS * sizeof(Part) <= MATRIX_BLOCK_TABLE, "parts end before the matrix blocks");
_Static_assert(MATRIX_BLOCK_TABLE + 32 * 0x200 <= RACE_FIELD_END, "matrix blocks end inside the storage");
#define vehicles ((Vehicle *)VEHICLE_TABLE)
#define racers ((Racer *)RACER_TABLE)
#define parts ((Part *)PART_TABLE)
#define vehicle_of_channel S16S(CHANNEL_VEHICLES)
#define engines ((Engine *)0x8013e0f0u)

/* Race and session state. Halfwords, written by the menus and the race frame on
 * the game thread. */
#define player_count S16_AT(0x800ce6a4u)
#define viewport S16_AT(0x800ce6a6u)            /* 1..4 while a view is built; the menus keep the selecting player here */
#define viewport_vehicle S16_AT(0x800ce6a8u)
#define now_channel S16_AT(0x800ce6aau)         /* channel of the car being updated */
#define now_vehicle S16_AT(0x80098398u)         /* and its vehicle record */
#define game_state S16_AT(0x800ce6acu)          /* STATE_...; docs/game-states-source.md */
#define race_phase S16_AT(0x800ce6b0u)          /* PHASE_... */
#define phase_timer S16_AT(0x800ce6b2u)
#define race_mode S16_AT(0x800ce6b4u)           /* MODE_... */
#define championship_rounds S16_AT(0x800ce6b6u)
#define race_round S16_AT(0x800ce6bau)
#define checkpoint_index S16_AT(0x800ce76au)
#define checkpoint_lap_now S16_AT(0x800ce76cu)
#define arcade_time S16_AT(0x800ce76eu)
#define arcade_time_left S16_AT(0x800ce776u)
#define demo_timer S16_AT(0x800ce780u)
#define lap_count S16_AT(0x800ce78cu)
#define race_circuit S16_AT(0x800ce794u)
#define race_difficulty S16_AT(0x800ce79cu)     /* 0 novice, 1 expert */
#define race_reversed S16_AT(0x800ce7a8u)
#define field_size S16_AT(0x800ce7acu)
#define pit_stops_enabled S16_AT(0x800ce7b0u)   /* also turns tire wear on */
#define split_layout S16_AT(0x800ce7bcu)
#define show_mph S16_AT(0x800ce802u)
#define pause_menu S16_AT(0x800ce808u)
#define pause_cursor U16_AT(0x800ce810u)
#define demo_circuit S16_AT(0x800ce774u)
#define demo_shot_ticks S16_AT(0x800ce782u)     /* left of the attract mode's camera shot */
#define chosen_manual_gearbox S16S(0x800ce7f8u) /* by player */
#define catch_up_setting S16_AT(0x800ce7b4u)
#define computer_pace S16_AT(0x8009873au)       /* base pace of the computer cars */
#define pit_box_channel S16S(0x80098efcu)       /* the computer car in pit box 0 or 2; 0 is free */
#define pit_stop_turn S16_AT(0x80099194u)       /* the last pit stop length a computer car took, 0 to 9 */
#define circuit_pictures ((const u32 *)0x801265b0u)     /* outline of each circuit */
#define category_open S16S(0x800985c0u)         /* car categories the player may choose */
/* The frame under construction: matrices, then lights, for each task. */
#define SCENE_MATRICES 0x800a6738u
#define SCENE_LIGHTS 0x800a2fc0u
/* The names the players entered, by channel from 1, ended by 0. */
#define NAME_ROOM 13
#define player_name(channel) (U8S(0x800a4819u) + (s32)(channel) * NAME_ROOM)
#define turn_signs_off S16_AT(0x800ce7b8u)      /* only ever set to 0 */
#define start_ticks S16_AT(0x800ce7c4u)         /* the countdown, two each update; guest/hud_dispatch.c */
/* Written, but nothing reads them for a purpose; docs/guest-naming.md. */
#define unused_8009b19c S16_AT(0x8009b19cu)
#define unused_8009b1ac S16_AT(0x8009b1acu)
#define unused_80098ef4 S16_AT(0x80098ef4u)
#define unused_800ce770 S16_AT(0x800ce770u)     /* 0 in the menus, 1 in a demo */
/* The controller page of the options: 1 is semi-analog steering. */
#define semi_analog(port) UHALF(0x800a3a18u, port)
#define banner_phase S16S(0x80098718u)          /* by player; the banners of guest/finish_banner.c */
#define banner_clock S16S(0x80098728u)
#define nearest_racer S16_AT(0x800a2becu)       /* nearest other car, set by the vehicle update */
#define nearest_distance F32_AT(0x800a2bf0u)
#define nearest_sound S16_AT(0x800a2bf4u)       /* docs/game-flow-source.md */

/* Frame, screen fade and display list. */
#define game_tick S32_AT(0x800a2d00u)           /* retraces since the start */
#define fade_step S16_AT(0x800a2d04u)
#define fade_delay S16_AT(0x800a2d06u)
#define fade_level S16_AT(0x800a2d08u)          /* 0 is black */
#define FADE_CLEAR 255
#define task_index S16_AT(0x8008c184u)          /* which of the two frame buffers and task slots is being built */
#define matrix_index S16_AT(0x800986b8u)        /* next free matrix of the frame */
#define asset_segment U32_AT(0x800a39c8u)
#define display_list_cursor U32_AT(0x800a39ccu)
#define track_header (*(TrackHeader **)0x80098238u)

/* Input. */
#define connected_ports U8_AT(0x800a39d8u)      /* one bit for each port */
#define menu_port S16_AT(0x800a39dau)           /* port that drives the menus; negative when any may */
#define steering_work S16_AT(0x80098694u)       /* steering demand being worked out, degrees */
/* Halfwords per port, from 0. A handled button moves from pressed to consumed. */
#define pressed_buttons(port) UHALF(0x800a3a00u, port)
#define consumed_buttons(port) UHALF(0x800a39f8u, port)
#define controller_pads ((Pad *)0x800a39e0u)     /* what guest/pad_reading.c read last */
#define selected_pad (*(Pad **)0x800a39dcu)
#define menu_repeat(port) HALF(0x800a3a08u, port)
#define control_scheme(port) UHALF(0x800a3a10u, port)
/* Rumble updates left and wanted strength (docs/rumble-triggers.md). */
#define rumble_ticks(port) S32_AT(0x800a3a30u + (u32)((s32)(port) * 4))
#define rumble_intensity(port) S32_AT(0x800a3a40u + (u32)((s32)(port) * 4))

/* Volumes and music chosen in the menus. */
#define music_volume S16_AT(0x800a2be0u)
#define effects_volume S16_AT(0x800a2be2u)
#define music_track S16_AT(0x800a2be4u)

/* Boot, retraces and the frame's tasks. */
#define television_type U32_AT(0x80000300u)
enum { NTSC = 1, MPAL = 2 };                    /* television_type */
#define video_mode(number) (0x8008c360u + (u32)(number) * 0x50u)    /* the library's table */
#define VIDEO_MODE_NTSC_RACE video_mode(4)
#define VIDEO_MODE_NTSC video_mode(6)
#define VIDEO_MODE_MPAL_RACE video_mode(32)
#define VIDEO_MODE_MPAL video_mode(34)
#define tasks_in_flight S16_AT(0x80098270u)
#define pad_requests S16_AT(0x80098272u)
#define scheduler_queue U32_AT(0x80098848u)
#define last_frame_retraces S16_AT(0x8008c188u)
#define task_matrices U32_AT(0x800a2bfcu)
#define perspective_scale U16_AT(0x800a2dbcu)
#define task_view S16_AT(0x800a2dbeu)
#define clock_cycles U64_AT(0x8011eec0u)
#define clock_last_count U32_AT(0x8011eec8u)

/* Sound. */
#define track_volume S16S(0x80088e3cu)          /* by music track */
#define music_rom(track) U32_AT(0x80088e20u + (u32)((s32)(track) * 4))
#define sound_player_address U32_AT(0x8008c1acu)
#define mixer_address U32_AT(0x8008d0f0u)       /* the synthesizer's Mixer */

/* Menus. The first five are fields of menu_state, guest/menu_input.h. */
#define menu_screen S16_AT(0x80098560u)
#define menu_next S16_AT(0x80098562u)
#define menu_depth S16_AT(0x80098564u)
#define menu_history S16S(0x80098568u)
#define menu_next_item S16_AT(0x8009858eu)
#define menu_highlight S16_AT(0x80098592u)
#define menu_screen_step S16_AT(0x80098596u)
#define menu_highlight_step S16_AT(0x80098598u)
#define shown_port S16_AT(0x80089a90u)
#define victory_player S16_AT(0x800985d0u)
#define record_page S16_AT(0x800985d8u)
#define record_blink S16S(0x800985e0u)          /* frames a new record keeps blinking */
#define light_vector (&menu_repeat(0))          /* the menu scene's; menu_repeat in a race */
#define points_of_place S16S(0x801ea164u)
#define standing_points S16S(0x80901200u)       /* by channel, relocated */
#define standing_place S16S(0x80901300u)
#define saved_result S16_AT(0x800ce6b8u)
#define demo_scene S16_AT(0x800ce778u)
#define model_of_player S16S(0x800ce7e6u)       /* from 1 */
#define chosen_models S16S(0x800ce7e8u)         /* the same, from 0 */
#define computer_models S16S(0x80901000u)

/* Choices for each championship round. */
#define chosen_difficulty S16_AT(0x800ce7a4u)   /* 0 novice, 1 expert */
#define chosen_circuit S16S(0x800ce6c0u)
#define chosen_laps S16S(0x800ce6e0u)
#define chosen_reversed S16S(0x800ce700u)
#define chosen_pit_stops S16S(0x800ce720u)

/* Controller Paks and saving. */
#define selected_note S16_AT(0x800985f0u)
#define save_prompt S16_AT(0x800985f2u)
#define pak_message S16_AT(0x800985f4u)
#define pak_search S16_AT(0x800985f6u)
#define save_port S16_AT(0x800985f8u)
#define shared_pads S16_AT(0x800a3a28u)
#define pak_state S32_AT(0x800a3a2cu)
#define save_possible S16_AT(0x800a3a50u)
#define save_declined S16_AT(0x800a3a52u)
#define save_file_exists S16_AT(0x800a3a54u)
#define records_settled S16_AT(0x800a3a56u)
#define save_needed S16_AT(0x800a3a58u)
#define saved_progress U16_AT(0x800a4170u)
#define pak_port S32_AT(0x80110f48u)           /* the Controller Pak in use; guest/pak_state.h */
#define pak_notes_allowed S32_AT(0x80111044u)
#define pak_notes_used S32_AT(0x80111048u)
#define pak_free_bytes S32_AT(0x8011104cu)
#define last_request U8_AT(0x8011c680u)
#define pad_port_count U8_AT(0x8011c681u)

/* Text. */
#define glyph_width S16S(0x8015da8au)
#define glyph_left S16S(0x8016f650u)
#define text_buffer U8S(0x801797e0u)
#define text_buffer_signed ((s8 *)text_buffer)     /* the same bytes */

/* Scene, sky and fog. */
#define cloth_waves S16_AT(0x800a2d0au)         /* nonzero moves the menu flag */
#define camera_segments S16S(0x800a2f28u)       /* by channel */
#define sky_heading F32_AT(0x800a2f8cu)
#define sky_pitch F32_AT(0x800a2f90u)
#define sky_roll F32_AT(0x800a2f98u)
#define cached_light S16_AT(0x800a2fa0u)        /* row of the track's light and sky tables */
#define cached_light_scale F32_AT(0x800a2fa4u)
/* The sun of the track's environment, for car shadows and the flare. */
#define light_x F32_AT(0x800a2fa8u)
#define light_z F32_AT(0x800a2facu)
#define light_along_x F32_AT(0x800a2fb0u)
#define light_along_z F32_AT(0x800a2fb4u)
#define sun_heading S16_AT(0x800a2fb8u)         /* degrees */
#define light_count S16_AT(0x800a2fbau)
#define fog_near S16_AT(0x800a39c0u)
#define fog_far S16_AT(0x800a39c2u)
#define fog_red U8_AT(0x800a39c4u)
#define fog_green U8_AT(0x800a39c5u)
#define fog_blue U8_AT(0x800a39c6u)
#define static_tail S16_AT(0x800a5ee0u)         /* last objects of the two object lists */
#define moving_tail S16_AT(0x800a5ee2u)
#define free_links S16S(0x800b6738u)            /* by object list, then smoke puffs */
#define used_links S16S(0x800b6748u)
#define drawn_count S16_AT(0x800b6742u)
#define drawn_segments S16S(0x800b6758u)        /* track segments, -1 after the last */
#define last_object S16_AT(0x800b6782u)         /* set by both object spawners */
#define track_object S16_AT(0x800ce67cu)        /* the track's own object */
#define default_rows (*(MatrixRow **)0x800b9814u)   /* copied into each new matrix block */
#define shadow_shape ((MatrixRow *)0x8013d2d8u)
#define skid_vertex_count S16_AT(0x800bb078u)
#define newest_mark S16S(0x800bf080u)
#define wheel_triangle S16S(0x800bf1a0u)        /* by channel and wheel */
#define tire_trails S16S(0x800bf0c0u)

/* Race tables. */
#define steering_rate S16S(0x80089170u)         /* degrees an update */
#define mistake_interval S16S(0x8008940cu)      /* docs/race-ai-source.md */
#define notice_blocked S16S(0x800987e8u)        /* by channel; a lap time is on screen */
#define best_lap_ticks S32_AT(0x80098844u)
#define gear_speed S16_AT(0x800983a4u)          /* rev/min */
#define gear_limit S16_AT(0x800983a6u)

/* Pit audio scratch. */
#define pit_voice S32_AT(0x80229c88u)
#define pit_table_word U32_AT(0x801e9eb4u)

/* Fixed scratch. The original keeps its locals and loop counters in globals
 * that other code also uses, so every one is stored as before. A halfword here
 * holds something else in almost every function: 0x8009869C alone is a vehicle,
 * a pit box, a smoke puff and a track segment. The names below say only how
 * most code uses the slot. A file where a slot has one clear role may add an
 * alias, `#define trail scratch_vehicle`, but not a second address. */
#define scratch_vehicle S16_AT(0x8009869cu)
#define part_index S16_AT(0x800986a0u)
#define block_index S16_AT(0x800986a8u)
#define viewport_port S16_AT(0x800986c8u)
#define counter S16_AT(0x800986d8u)
#define row S16_AT(0x800986e8u)                 /* often a vehicle category */
#define second_index S16_AT(0x800986f8u)
#define hits S16_AT(0x80098708u)
#define fourth_index S16_AT(0x8009870au)        /* a bit mask in the wheel and port loops */
#define third_index S16_AT(0x80098730u)
#define leader_channel S16_AT(0x80098736u)
#define scratch S16_AT(0x80098830u)
#define scratch_word S32_AT(0x80098840u)
#define from_waypoint S16_AT(0x800ce688u)
#define to_waypoint S16_AT(0x800ce68au)
#define reverse_waypoint S16_AT(0x800ce68cu)
#define angle F32_AT(0x800ce788u)
#define work F32_AT(0x800ce790u)
#define work_b F32_AT(0x800ce798u)
#define reach F32_AT(0x800ce7a0u)
#define sine F32_AT(0x800ce7c0u)
#define cosine F32_AT(0x800ce7c8u)
#define local_x F32_AT(0x8009884cu)
#define local_y F32_AT(0x80098890u)
#define local_z F32_AT(0x800988d8u)
#define delta_x F32_AT(0x800a2bb0u)
#define delta_y F32_AT(0x800a2bb4u)
#define delta_z F32_AT(0x800a2bb8u)
#define wall_x F32_AT(0x800988e4u)              /* a point on the wall, set by find_wall */
#define wall_z F32_AT(0x80098cd0u)
#define along_x F32_AT(0x800a2bbcu)             /* unit direction of the wall */
#define along_z F32_AT(0x800a2bc4u)
#define tangent_x F32_AT(0x80098ef0u)
#define tangent_z F32_AT(0x80099190u)
#define near_x F32_AT(0x80098e58u)
#define near_y F32_AT(0x80098e98u)
#define near_z F32_AT(0x80098ec0u)
#define wheel_spin F32_AT(0x800983b8u)
#define unsigned_index U16_AT(0x80098696u)
#define index_a S16_AT(0x800986a4u)
#define index_b S16_AT(0x80098732u)
#define leader_lap index_b                      /* the lap that the banner is for */
#define corner_a S16_AT(0x800987a0u)
#define corner_b S16_AT(0x800987e0u)
#define corner_c S16_AT(0x800987f0u)
#define corner_d S16_AT(0x80098818u)
#define vector_y F32_AT(0x80098ca8u)
#define tangent_y F32_AT(0x80098ef8u)
#define frame_x F32_AT(0x8009b198u)
#define frame_y F32_AT(0x8009b1a8u)
#define frame_z F32_AT(0x8009b1d0u)
#define frame_side_x F32_AT(0x8009b1d4u)
#define frame_side_y F32_AT(0x8009b1d8u)
#define frame_side_z F32_AT(0x8009b1dcu)
#define frame_up_x F32_AT(0x8009b1e0u)
#define frame_up_y F32_AT(0x800a2ba8u)
#define frame_up_z F32_AT(0x800a2bacu)
#define point_b_x F32_AT(0x800a2bc8u)
#define point_b_z F32_AT(0x800a2bd0u)
#define point_c_x F32_AT(0x800a2bd4u)
#define point_c_z F32_AT(0x800a2bdcu)
#define pitch_rate F32_AT(0x800a2be8u)
#define triangle_address U32_AT(0x800ce684u)
#define fixed_sin_high S16_AT(0x800ce7aeu)
#define fixed_cos_high S16_AT(0x800ce7b2u)
#define fixed_sin_low U16_AT(0x800ce7b6u)
#define fixed_cos_low U16_AT(0x800ce7bau)
#define fixed_value S32_AT(0x800ce7e0u)
#define fixed_negative_high S16_AT(0x800ce7f4u)
#define fixed_negative_low U16_AT(0x800ce800u)

/* Notices, one per channel, and the updates each stays on screen. */
#define notice S16S(0x800986aeu)
#define notice_ticks S16S(0x800986beu)
/* Signs beside the road, in the same form: which one, and the updates left. */
#define turn_sign S16S(0x800986ceu)
#define turn_sign_ticks S16S(0x800986deu)
#define pit_sign S16S(0x800986eeu)
#define pit_sign_ticks S16S(0x800986feu)

/* Camera tables, one entry per channel, relocated from 0x800A2D10 onward to
 * one 0x100-byte page each. Positions are world units; targets are world
 * units divided by 100 except in the intro. */
#define camera_view S16S(RACE_FIELD_BASE)
#define camera_distance ((u16 *)0x80900100u)
#define camera_heading S16S(0x80900200u)        /* degrees added to the car's course */
#define camera_ceiling S16S(0x80900300u)
#define camera_course_x F32S(0x80900400u)       /* smoothed direction of travel */
#define camera_course_z F32S(0x80900500u)
#define camera_x F32S(0x80900600u)
#define camera_y F32S(0x80900700u)
#define camera_z F32S(0x80900800u)
#define camera_target_x F32S(0x80900900u)
#define camera_target_y F32S(0x80900a00u)
#define camera_target_z F32S(0x80900b00u)
#define camera_forward_z F32S(0x80900c00u)
#define camera_forward_x F32S(0x80900d00u)
#define camera_bearing S16S(0x80900e00u)        /* degrees */

/* Services that many sources call. A name here is an alias of the recomp's own
 * symbol, which stays the entry's name in the symbol table, in the source that
 * defines it and in the evidence. Other services keep that name.
 *
 * The original bodies read only the low halfword of an s16 argument, and ROM
 * callers need not extend it. Replaced entries therefore take s32 and narrow. */
f32 square_root(f32 square);
f32 sine_of(f32 radians);
f32 cosine_of(f32 radians);
void play_sound(s32 sound, f32 pitch, s32 volume, s32 pan, s32 echo);
void change_screen(s32 screen);         /* remembers the old one for Back */
void draw_large_text(u32 text, s32 x, s32 y, f32 scale, s32 opacity);
void draw_chrome_text(s32 text, s32 x, s32 y, s32 centered);
void draw_small_text(s32 text, s32 x, s32 y, s32 centered);
void write_number(s32 value, s32 digits, s32 trim);

#endif
