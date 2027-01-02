#ifndef LAMBO_GUEST_HOST_SETTINGS_H
#define LAMBO_GUEST_HOST_SETTINGS_H

#include "host_seam.h"
#include "camera_orbit.h"
#include "hud_style.h"
#include "physics_options.h"
#include "car_paint.h"
#include "rival_options.h"
#include "showroom.h"

/* Player settings, cheats and imported content. The host answers from its own
 * state and writes no guest memory. An `authored` argument is the game's own
 * value, which is also the answer when the feature is off. */

/* Driving. Kinds and bits of the input sample: guest/vehicle_update.c. Kind 2,
 * the steering settings, holds the original dead zone of 4. */
HOST_ANSWER(u32 lambo_vehicle_input(u32 port, u32 kind), kind == 2 ? 4 : 0)
/* The throttle cap of a computer car that faces the wrong way. */
HOST_ANSWER(u32 lambo_ai_maneuver_cap_query(void), 100)
/* The speed that a computer car slows down to for a turn, and how long its driver's
 * mistakes last. The weather changes both. */
HOST_ANSWER(f32 lambo_ai_turn_speed(f32 authored), authored)
HOST_ANSWER(s32 lambo_ai_mistake_ticks(s32 authored), authored)
/* One enum rival_option for this race. */
HOST_ANSWER(s32 lambo_rival_option(s32 option), 0)
HOST_ANSWER(s32 lambo_get_automatic_pit_stops(void), 0)
/* One enum physics_option for this update. */
HOST_ANSWER(s32 lambo_physics_option(s32 option), 0)
/* Extra seconds added at each Arcade checkpoint: 0 on Hard, 2 on Moderate, 4 on Easy. */
HOST_ANSWER(s32 lambo_arcade_checkpoint_bonus(void), 0)

/* 1 while the whole race is drawn as in a mirror, and steering has to follow. */
HOST_ANSWER(s32 lambo_is_mirrored(void), 0)
/* The lap to beat in 60ths of a second, when the save has no room for this course. The
 * host then keeps the record. Negative for the game's own records. */
HOST_ANSWER(s32 lambo_lap_record(void), -1)
/* A player, from 0, has driven a lap of this many 60ths of a second. 0 when it is no match
 * for the lap to beat, because the race began at another game or physics rate. */
HOST_ANSWER(s32 lambo_lap_done(s32 player, s32 lap_ticks), 1)

/* The copy of a car with paint of a player's own, from 0: one enum car_paint_part. */
HOST_ANSWER(u32 lambo_car_paint(s32 player, s32 model, s32 part), 0)

/* Cheats. */
HOST_ANSWER(s32 lambo_get_extra_vehicles(void), 0)
HOST_ANSWER(s32 lambo_get_reverse_tracks(void), 0)
HOST_ANSWER(s32 lambo_is_countdown_frozen(void), 0)
HOST_ANSWER(s32 lambo_is_race_clock_frozen(void), 0)

/* Menus. Options are listed in option_ids.h. */
HOST_ANSWER(s32 lambo_skip_copyright_screen(void), 0)
/* Offer RESTART in every race and RACE AGAIN after one. */
HOST_ANSWER(s32 lambo_quick_restart(void), 0)
/* The car screen as a showroom: one enum showroom_part. */
HOST_ANSWER(f32 lambo_showroom(s32 part), 0.0f)
HOST_ANSWER(double lambo_get_menu_stick_sensitivity(void), 1.0)
HOST_ANSWER(s32 lambo_option_value(s32 option), 0)
HOST_ANSWER(s32 lambo_option_available(s32 option), 0)
HOST_EVENT(void lambo_option_step(s32 option, s32 direction))

/* 1 when the port manages the Controller Pak itself: records load and save
 * without questions, and the Rumble Pak insertion notice is skipped. */
HOST_ANSWER(s32 lambo_is_pak_automatic(void), 0)

/* The start grid. Entrant 0 is player 1, and place 0 the back of the grid. */
HOST_ANSWER(s32 lambo_race_grid_place(s32 entrant), entrant)
HOST_ANSWER(s32 lambo_race_grid_slot(s32 place, s32 authored), authored)

/* Cameras, in degrees and world units. */
/* `view` is 1 to 4, or 0 for a projection that several views share. */
HOST_ANSWER(f32 lambo_flow_view_fov(f32 authored, s32 view), authored)
HOST_ANSWER(f32 lambo_race_camera_distance(f32 authored), authored)
HOST_ANSWER(f32 lambo_race_camera_height(f32 authored), authored)
/* The view a racing player asked for: a row of the game's distance table. */
HOST_ANSWER(s32 lambo_race_camera_view(s32 channel, s32 authored), authored)
/* One enum camera_orbit part of the camera's own movement. */
HOST_ANSWER(f32 lambo_race_camera_orbit(s32 channel, s32 part), 0.0f)

/* What the world draws. The radius is in world units and the cone is the cosine
 * of its half angle. docs/scene-builder-source.md. */
HOST_ANSWER(f32 lambo_scene_radius(f32 authored, s32 circuit, s32 players), authored)
HOST_ANSWER(double lambo_scene_cone(double authored), authored)
HOST_ANSWER(s32 lambo_scene_object_distance(s32 distance), distance)
HOST_ANSWER(u32 lambo_scene_scenery(u32 authored), authored)
HOST_ANSWER(s32 lambo_scene_row_entry(s32 authored, s32 slot), authored)
HOST_ANSWER(u32 lambo_scene_row_more(u32 authored, s32 next_slot), authored)
HOST_ANSWER(u32 lambo_scene_drawn_slot(u32 count), count)
HOST_ANSWER(s32 lambo_flow_sky_visible(s32 authored), authored)
HOST_ANSWER(s32 lambo_is_sun_hidden(void), 0)
/* Part 0 is sun_x of guest/sun_flare.c and part 1 the sky pitch for sun_y. */
HOST_ANSWER(f32 lambo_get_sun_line(s32 part, f32 authored), authored)

/* 1 when the player wants the rear-view mirror and the renderer can draw it. */
HOST_ANSWER(s32 lambo_mirror_shown(void), 0)

/* 0 when the host draws smoke, dust and tire marks instead of the game. */
HOST_ANSWER(s32 lambo_original_effects(void), 1)

/* Imported courses. */
HOST_ANSWER(s32 lambo_scene_row_residual(u32 segment, u32 axis), 0)
HOST_ANSWER(u32 lambo_scene_near_row(void), 0)
HOST_ANSWER(s32 lambo_get_map_percent(void), 100)

/* Heads-up display. One enum hud_style for this frame. */
HOST_ANSWER(s32 lambo_hud_style(void), HUD_STYLE_ORIGINAL)
HOST_ANSWER(s32 lambo_hud_blue_bar_removed(void), 0)
HOST_ANSWER(s32 lambo_get_tire_display(void), 0)
HOST_ANSWER(u32 lambo_get_digit_texture(s32 digit, u32 address), address)

#endif
