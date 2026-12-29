#ifndef LAMBO_GUEST_GAME_FLOW_H
#define LAMBO_GUEST_GAME_FLOW_H

#include "display_commands.h"
#include "flow_seam.h"
#include "race_world.h"
#include "task_slot.h"

/* USA guest bindings for the race frame state machine at 0x800024F8. What
 * other sources use too is in guest_globals.h. Unknown storage keeps its
 * address as its name. Layouts, widths and evidence: docs/game-flow-source.md. */

/* The pause owner's port is kept in menu_port. Stick samples are s8 pairs at +2 and +3 of 6-byte pad records. */
#define BUTTON_START 0x1000
#define BUTTONS_CONFIRM 0x9000

/* ROM constants. */
#define NEAREST_RESET F32_AT(0x8008d690u)
#define NEAREST_AUDIBLE F32_AT(0x8008d694u)
#define NEAREST_RANGE F32_AT(0x8008d698u)
#define PITCH_SCALE_A F64_AT(0x8008d6a0u)
#define PITCH_SCALE_B F64_AT(0x8008d6a8u)
#define FAR_PLANE_FULL F32_AT(0x8008d6e0u)
#define FAR_PLANE_QUAD F32_AT(0x8008d6e4u)
#define HALF_TURN F64_AT(0x8008d700u)

/* Shared scratch. Later code reads these, so every store is kept. */
#define scratch_angle angle
#define scratch_distance work

/* Ordered game services called by the recovered body. */
void stop_effects_and_leave_race(void);
void stop_race_effects(void);
void update_pace_control(void);
void draw_scene(s32 root);
void draw_smoke(s32 view);
void draw_sky(void);
void update_skid_marks(void);
void draw_skid_marks(void);
void update_vehicles(s32 first_vehicle);
void reset_player_tire_sounds(void);
void update_car_shadows(void);
void update_puff_lists(void);
void update_race_camera(void);
void draw_lens_flare(void);
void draw_race_hud(void);
void resolve_car_contacts(void);
void change_sound(s32 sound, s32 fields, f32 volume, s32 pitch, s32 pan);
void set_sound_echo(s32 sound, s32 value);
void stop_sound(s32 sound);
s32 sound_in_use(s32 sound);
void stop_music(void);
void request_rumble(s32 port, s32 intensity);
void place_pit_scene(f32 x, f32 y, f32 z, f32 turn_sine, f32 turn_cosine, s32 view);
void make_perspective_matrix(u32 matrix, u32 perspective, f32 fov, f32 aspect, f32 near, f32 far, f32 scale);

#endif
