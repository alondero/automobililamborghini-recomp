#ifndef LAMBO_GUEST_GAME_FLOW_H
#define LAMBO_GUEST_GAME_FLOW_H

#include "flow_seam.h"

/* USA guest bindings for the race frame state machine at 0x800024F8. All
 * accesses compile for the big-endian MIPS guest and are never cast over host
 * RDRAM. Unknown storage keeps its address as its name. Racer, vehicle,
 * camera and racer-to-body tables use the port's expanded race-field storage.
 * Layouts, widths and evidence: docs/game-flow-source.md. */
typedef signed char s8;
typedef unsigned char u8;
typedef signed short s16;
typedef unsigned short u16;
typedef signed int s32;
typedef unsigned int u32;
typedef float f32;
typedef double f64;

#define S8_AT(address) (*(s8 *)(u32)(address))
#define U8_AT(address) (*(u8 *)(u32)(address))
#define S16_AT(address) (*(s16 *)(u32)(address))
#define U16_AT(address) (*(u16 *)(u32)(address))
#define S32_AT(address) (*(s32 *)(u32)(address))
#define U32_AT(address) (*(u32 *)(u32)(address))
#define F32_AT(address) (*(f32 *)(u32)(address))
#define F64_AT(address) (*(f64 *)(u32)(address))
#define HALF(base, index) S16_AT((base) + (u32)((s32)(index) * 2))
#define UHALF(base, index) U16_AT((base) + (u32)((s32)(index) * 2))
#define WORD(base, index) S32_AT((base) + (u32)((s32)(index) * 4))

/* Dispatcher state (docs/camera-sequences.md, src/lambo_warp.c). */
#define player_count S16_AT(0x800ce6a4u)
#define viewport S16_AT(0x800ce6a6u)
#define viewport_body S16_AT(0x800ce6a8u)
#define current_channel S16_AT(0x800ce6aau)
#define game_state S16_AT(0x800ce6acu)
#define race_phase S16_AT(0x800ce6b0u)
#define phase_timer S16_AT(0x800ce6b2u)
#define race_mode S16_AT(0x800ce6b4u)
#define D_800CE6B6 S16_AT(0x800ce6b6u)
#define race_round S16_AT(0x800ce6bau)
#define demo_timer S16_AT(0x800ce780u)
#define race_circuit S16_AT(0x800ce794u)
#define race_reversed S16_AT(0x800ce7a8u)
#define field_size S16_AT(0x800ce7acu)
#define split_layout S16_AT(0x800ce7bcu)
#define pause_menu S16_AT(0x800ce808u)
#define pause_cursor U16_AT(0x800ce810u)

/* Screen transition. A transition starts by loading all three halfwords, and
 * the frame builder acts once D_800A2D08 has reached zero. */
#define D_800A2D04 S16_AT(0x800a2d04u)
#define D_800A2D06 S16_AT(0x800a2d06u)
#define D_800A2D08 S16_AT(0x800a2d08u)

/* Controller halfwords: one entry per port. The pause owner's port is kept in
 * menu_port. Stick samples are s8 pairs at +2 and +3 of 6-byte pad records. */
#define menu_port S16_AT(0x800a39dau)
#define pad_records U32_AT(0x800a39dcu)
#define consumed_buttons(port) UHALF(0x800a39f8u, port)
#define pressed_buttons(port) UHALF(0x800a3a00u, port)
#define menu_repeat(port) HALF(0x800a3a08u, port)
#define BUTTON_START 0x1000
#define BUTTONS_CONFIRM 0x9000

/* Rumble frames left and requested intensity, one word per port
 * (docs/rumble-triggers.md). Intensity 5 stops the motor. */
#define rumble_ticks(port) WORD(0x800a3a30u, port)
#define rumble_intensity(port) WORD(0x800a3a40u, port)

/* Relocated race tables: racers 0x800A5EE8 -> 0x80902000 (stride 0x84),
 * vehicles 0x800B69A8 -> 0x80910000 (stride 0x10C), racer-to-body map
 * 0x800CE818 -> 0x80901100, cameras 0x800A2D10.. -> 0x80900000.. */
#define RACER(index) (0x80902000u + (u32)(s32)(index) * 0x84u)
#define VEHICLE(index) (0x80910000u + (u32)(s32)(index) * 0x10cu)
#define BODY_OF(index) HALF(0x80901100u, index)
#define racer_s16(index, offset) S16_AT(RACER(index) + (offset))
#define racer_f32(index, offset) F32_AT(RACER(index) + (offset))
#define vehicle_s16(index, offset) S16_AT(VEHICLE(index) + (offset))
#define vehicle_f32(index, offset) F32_AT(VEHICLE(index) + (offset))

/* Racer +0x04 is the live rank and +0x06 the place frozen for the results.
 * Vehicle +0x0E is the controller channel: 5 and above are computer cars.
 * Racer +0x50 nonzero selects the pit view. Other offsets stay raw. */
#define RACER_RANK 0x04
#define RACER_PLACE 0x06
#define RACER_PIT_VIEW 0x50
#define VEHICLE_CHANNEL 0x0e
#define FIRST_AI_CHANNEL 5

#define camera_view(index) HALF(0x80900000u, index)
#define camera_distance(index) HALF(0x80900100u, index)
#define camera_distance_raw(index) UHALF(0x80900100u, index)
#define camera_heading(index) HALF(0x80900200u, index)
#define camera_x(index) F32_AT(0x80900600u + (u32)(s32)(index) * 4u)
#define camera_z(index) F32_AT(0x80900800u + (u32)(s32)(index) * 4u)
#define camera_forward_z(index) F32_AT(0x80900c00u + (u32)(s32)(index) * 4u)
#define camera_forward_x(index) F32_AT(0x80900d00u + (u32)(s32)(index) * 4u)
/* Default chase distances: six halfwords per camera view, by player count,
 * with column 5 for the side-by-side two-player layout. */
#define default_distance(view, column) \
    S16_AT(0x8013e610u + (u32)((s32)(view) * 12 + (s32)(column) * 2))

/* Race result halfwords: 0x60 bytes per racer, 8 bytes per round. */
#define RESULT(racer, round) (0x80098c78u + (u32)((s32)(racer) * 0x60 + (s32)(round) * 8))

/* Pit boxes, also used by the vehicle updater: three 16-byte x, y, z, angle records per circuit. */
#define PIT_PLACE(circuit, index) \
    (0x801e9eccu + (u32)((s32)(circuit) * 0x30 + (s32)(index) * 0x10))

/* Double-buffered graphics task slots. */
#define task_index S16_AT(0x8008c184u)
#define TASK_STRIDE 0x7a50
#define TASK_SLOTS 0x800bf1d8u
#define task_matrices U32_AT(0x800a2bfcu)
#define display_list_cursor U32_AT(0x800a39ccu)
#define perspective_scale U16_AT(0x800a2dbcu)
/* The RSP takes segment-zero addresses: KSEG0 with the top bit removed. */
#define PHYSICAL(address) ((u32)(address) + 0x80000000u)

/* Environment: fog range, fog colour, light variant and track header. */
#define fog_near S16_AT(0x800a39c0u)
#define fog_far S16_AT(0x800a39c2u)
#define fog_red U8_AT(0x800a39c4u)
#define fog_green U8_AT(0x800a39c5u)
#define fog_blue U8_AT(0x800a39c6u)
#define environment_variant S16_AT(0x800a2fa0u)
#define cached_light_scale F32_AT(0x800a2fa4u)
#define track_header U32_AT(0x80098238u)

/* Nearest other car: racer index, distance, and engine-sound hold counter.
 * Written by the vehicle updater during this frame. */
#define nearest_racer S16_AT(0x800a2becu)
#define nearest_distance F32_AT(0x800a2bf0u)
#define nearest_sound S16_AT(0x800a2bf4u)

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
#define D_8009869C S16_AT(0x8009869cu)
#define matrix_count S16_AT(0x800986b8u)
#define D_800986D8 S16_AT(0x800986d8u)
#define D_800986E8 S16_AT(0x800986e8u)
#define D_800986F8 S16_AT(0x800986f8u)
#define D_80098736 S16_AT(0x80098736u)
#define D_80098830 S16_AT(0x80098830u)
#define D_8009B19C S16_AT(0x8009b19cu)
#define D_8009B1AC S16_AT(0x8009b1acu)
#define delta_x F32_AT(0x800a2bb0u)
#define delta_z F32_AT(0x800a2bb8u)
#define D_800A2D0A S16_AT(0x800a2d0au)
#define D_800A2DBE S16_AT(0x800a2dbeu)
#define light_count S16_AT(0x800a2fbau)
#define D_800A39C8 U32_AT(0x800a39c8u)
#define scene_root_near S16_AT(0x800a5ee0u)
#define scene_root_far S16_AT(0x800a5ee2u)
#define drawn_count S16_AT(0x800b6742u)
#define D_800BB078 S16_AT(0x800bb078u)
#define D_800C6C20 0x800c6c20u
#define scratch_angle F32_AT(0x800ce788u)
#define scratch_distance F32_AT(0x800ce790u)
#define D_800CE798 F32_AT(0x800ce798u)
#define D_800CE7A0 F32_AT(0x800ce7a0u)
#define D_800CE7C0 F32_AT(0x800ce7c0u)
#define D_800CE7C8 F32_AT(0x800ce7c8u)

/* Static display lists. */
#define DL_8011EF98 0x8011ef98u
#define DL_VIEW_FULL 0x8011efd8u
#define DL_VIEW_TOP 0x8011eff8u
#define DL_VIEW_BOTTOM 0x8011f010u
#define DL_VIEW_TOP_PIT 0x8011f028u
#define DL_VIEW_BOTTOM_PIT 0x8011f040u
#define DL_VIEW_LEFT 0x8011f058u
#define DL_VIEW_RIGHT 0x8011f070u
#define QUAD_VIEWS 0x8011f0e8u
#define DL_8011F100 0x8011f100u
#define DL_8011F130 0x8011f130u
#define DL_8011F178 0x8011f178u
#define DL_8011F1C0 0x8011f1c0u
#define DL_8011F208 0x8011f208u
#define DL_8011F2A0 0x8011f2a0u
#define D_80344800 0x80344800u

/* Ordered game services called by the recovered body. */
void func_80008E90(void);
void func_80008ECC(void);
void func_80009158(void);
void func_8000A6C0(s32 root);
void func_8000F068(s32 view);
void func_800102D8(void);
void func_800152BC(void);
void func_800165FC(void);
void func_80019D20(s32 first_vehicle);
void func_800256C0(void);
void func_8002807C(void);
void func_80031960(void);
void func_80032450(void);
void func_80036854(void);
void func_80050860(void);
void func_800657CC(void);
void func_80066F84(s32 sound, f32 volume, s32 pitch, s32 pan, s32 unused);
void func_800671F8(s32 sound, s32 fields, f32 volume, s32 pitch, s32 pan);
void func_80067328(s32 sound, s32 value);
void func_800673A0(s32 sound);
s32 func_80067428(s32 sound);
void func_800676B4(void);
void func_8006A8B4(s32 port, s32 intensity);
void func_80071148(f32 x, f32 y, f32 z, f32 sine, f32 cosine, s32 view);
void func_80075500(u32 matrix, u32 perspective, f32 fov, f32 aspect, f32 near, f32 far, f32 scale);
f32 func_80075720(f32 value);
f32 func_80075730(f32 angle);
f32 func_800758F0(f32 angle);

/* Host seams. lambo_flow_seam passes one enum flow_seam request. The two
 * queries return the value to use in place of the authored one. No seam
 * receives a guest pointer. */
void lambo_flow_seam(s32 request);
f32 lambo_flow_fov(f32 authored);
s32 lambo_flow_sky_visible(s32 authored);

#endif
