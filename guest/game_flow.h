#ifndef LAMBO_GUEST_GAME_FLOW_H
#define LAMBO_GUEST_GAME_FLOW_H

#include "flow_seam.h"
#include "race_world.h"

/* USA guest bindings for the race frame state machine at 0x800024F8. What
 * other sources use too is in guest_globals.h. Unknown storage keeps its
 * address as its name. Layouts, widths and evidence: docs/game-flow-source.md. */

#define WORD(base, index) S32_AT((base) + (u32)((s32)(index) * 4))

/* The pause owner's port is kept in menu_port. Stick samples are s8 pairs at +2 and +3 of 6-byte pad records. */
#define pad_records U32_AT(0x800a39dcu)
#define BUTTON_START 0x1000
#define BUTTONS_CONFIRM 0x9000

/* Default chase distances: six halfwords per camera view, by player count,
 * with column 5 for the side-by-side two-player layout. */
#define default_distance(view, column) \
    S16_AT(0x8013e610u + (u32)((s32)(view) * 12 + (s32)(column) * 2))

/* Pit boxes, also used by the vehicle updater: three 16-byte x, y, z, angle records per circuit. */
#define PIT_PLACE(circuit, index) \
    (0x801e9eccu + (u32)((s32)(circuit) * 0x30 + (s32)(index) * 0x10))

/* Double-buffered graphics task slots. */
#define TASK_STRIDE 0x7a50
#define TASK_SLOTS 0x800bf1d8u
/* The RSP takes segment-zero addresses: KSEG0 with the top bit removed. */
#define PHYSICAL(address) ((u32)(address) + 0x80000000u)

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
#define D_8009B19C S16_AT(0x8009b19cu)
#define D_8009B1AC S16_AT(0x8009b1acu)
#define D_800C6C20 0x800c6c20u
#define scratch_angle angle
#define scratch_distance work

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
void func_800671F8(s32 sound, s32 fields, f32 volume, s32 pitch, s32 pan);
void func_80067328(s32 sound, s32 value);
void func_800673A0(s32 sound);
s32 func_80067428(s32 sound);
void func_800676B4(void);
void func_8006A8B4(s32 port, s32 intensity);
void func_80071148(f32 x, f32 y, f32 z, f32 turn_sine, f32 turn_cosine, s32 view);
void func_80075500(u32 matrix, u32 perspective, f32 fov, f32 aspect, f32 near, f32 far, f32 scale);

/* Host seams. lambo_flow_seam passes one enum flow_seam request. The two
 * queries return the value to use in place of the authored one. No seam
 * receives a guest pointer. */
void lambo_flow_seam(s32 request);
f32 lambo_flow_fov(f32 authored);
s32 lambo_flow_sky_visible(s32 authored);

#endif
