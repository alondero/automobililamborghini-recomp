#ifndef LAMBO_GUEST_HOST_PRESENTATION_H
#define LAMBO_GUEST_HOST_PRESENTATION_H

#include "host_seam.h"
#include "flow_seam.h"
#include "hud_anchor.h"
#include "ghost_request.h"
#include "watch_request.h"

/* Requests around what the game draws and plays. The host may append commands
 * at display_list_cursor. Requests cross in a0 as numbers that never change
 * their meaning, and the host ignores one it does not know. */

/* Wide-screen brackets and overlays of the race frame and the 2D dispatcher. */
HOST_EVENT(void lambo_flow_seam(s32 request))   /* enum flow_seam */
HOST_EVENT(void lambo_hud_anchor(s32 request))  /* enum hud_anchor */

/* Display list spans of one emitter, named by its USA entry address. */
HOST_EVENT(void lambo_emitter_begin(u32 entry))
HOST_EVENT(void lambo_emitter_end(u32 entry))
HOST_EVENT(void lambo_scene_begin(void))
HOST_EVENT(void lambo_scene_end(void))
HOST_EVENT(void lambo_scene_object_begin(u32 object))
HOST_EVENT(void lambo_scene_object_end(void))
/* The brake lamp, inside its car's span. The object's end call closes it too. */
HOST_EVENT(void lambo_scene_lamp_begin(u32 object))

/* Rain on a road segment and behind a wheel. */
HOST_EVENT(void lambo_scene_road(u32 segment))
HOST_EVENT(void lambo_scene_spray(u32 object))

/* A corner of a car, by its channel, touched a wall at this place. */
HOST_EVENT(void lambo_wall_touch(s32 channel, f32 x, f32 z))

/* The car to drive against in a time trial. One enum ghost_request, and for GHOST_POSE the
 * object to move. */
HOST_ANSWER(s32 lambo_ghost(s32 request, s32 object), -1)

/* The replay and the photo mode: one enum watch_request. */
HOST_ANSWER(f32 lambo_watch(s32 request), 0.0f)

/* Menu overlays. */
HOST_EVENT(void lambo_car_card(void))
HOST_EVENT(void lambo_wdc_draw_name(s32 circuit))

/* Engine sounds; requests in guest/sound_effects.c. Nonzero when the host plays
 * the sound and the cartridge's must stay silent. */
/* The song, which a recording of the player can replace. Answers with the volume
 * that the cartridge's song must use. lambo_music_refresh() runs once per update
 * and answers with a new volume, or -1. */
enum music_request { MUSIC_START, MUSIC_VOLUME, MUSIC_STOP };
HOST_ANSWER(s32 lambo_music(s32 request, s32 volume), volume)
HOST_ANSWER(s32 lambo_music_refresh(void), -1)
HOST_ANSWER(s32 lambo_engine_sound(s32 request, s32 sound, f32 pitch, s32 volume, s32 pan, s32 fields, s32 delay), 0)
HOST_EVENT(void lambo_engine_sound_reset(void))

/* Read-only measurements for diagnostics and rumble. */
HOST_EVENT(void lambo_vehicle_observe(u32 kind, s32 authored, u32 snapshot))

/* Physics telemetry of a human car: a wheel and a wall contact, then the finished
 * update of that car. Speeds are in units per update. docs/physics-telemetry.md. */
HOST_EVENT(void lambo_physics_wheel(s32 wheel, f32 slip, f32 spin))
HOST_EVENT(void lambo_physics_wall(s32 corners, f32 away, f32 along))
HOST_EVENT(void lambo_physics_publish(s32 vehicle))

#endif
