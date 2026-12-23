#ifndef LAMBO_GUEST_VEHICLE_UPDATE_H
#define LAMBO_GUEST_VEHICLE_UPDATE_H
#include "race_world.h"

/* USA guest bindings for the vehicle update body at 0x80019120. What other
 * sources use too is in guest_globals.h, and the vehicle and racer records in
 * race_records.h. Layouts and evidence: docs/vehicle-source.md. */

typedef struct { u16 buttons; s8 stick_x, stick_y; u8 error, padding; } Pad;
#define expert_steering_curve ((s16*)0x80089174u)
#define novice_steering_curve ((s16*)0x800891f0u)
#define D_80089338 ((s16*)0x80089338u)
#define D_8008933C ((s16*)0x8008933cu)
#define D_80089340 ((s16*)0x80089340u)
#define D_8008934C ((s16*)0x8008934cu)
#define update_scratch_index row
#define D_80098EFC ((s16*)0x80098efcu)
#define D_80099194 (*(s16*)0x80099194u)
#define controller_pads ((Pad*)0x800a39e0u)
#define D_800A3A16 ((u16*)0x800a3a16u)
/* Steering a held stick asks for, by channel from 1; follows the stick slowly. */
#define steering_hold S16S(0x800a3a1eu)
#define D_8011269F ((u8*)0x8011269fu)
#define D_801126A1 ((u8*)0x801126a1u)
#define D_801126A3 ((u8*)0x801126a3u)
#define D_801126A5 ((u8*)0x801126a5u)
#define D_8013D2D8 ((s16*)0x8013d2d8u)
#define D_801E9EB8 ((s16*)0x801e9eb8u)
#define D_8020FBCB ((u8*)0x8020fbcbu)
#define D_8020FBDB ((u8*)0x8020fbdbu)
#define D_DBL_8008D9D0 (*(f64*)0x8008d9d0u)
#define D_DBL_8008D9D8 (*(f64*)0x8008d9d8u)
#define D_DBL_8008D9E0 (*(f64*)0x8008d9e0u)
#define D_DBL_8008D9E8 (*(f64*)0x8008d9e8u)
#define D_DBL_8008D9F0 (*(f64*)0x8008d9f0u)
#define D_DBL_8008D9F8 (*(f64*)0x8008d9f8u)
#define D_DBL_8008DA00 (*(f64*)0x8008da00u)
#define D_DBL_8008DA08 (*(f64*)0x8008da08u)
#define D_DBL_8008DA10 (*(f64*)0x8008da10u)
#define D_DBL_8008DA18 (*(f64*)0x8008da18u)
#define D_DBL_8008DA20 (*(f64*)0x8008da20u)
#define D_FLT_8008926C ((f32*)0x8008926cu)
#define D_FLT_80089344 ((f32*)0x80089344u)
#define D_FLT_80229C9C ((f32*)0x80229c9cu)
#define selected_pad (*(Pad**)0x800a39dcu)
#define D_800B9814 (*(s16**)0x800b9814u)
void func_80025834(s16);
void func_8002622C(void);
void func_80028250(void);
void func_80029DCC(void);
void func_8002A070(void);
void func_8002D37C(void);
u32 lambo_vehicle_input(u32 port, u32 kind);
void lambo_vehicle_observe(u32 kind, s32 authored, u32 snapshot);
#endif
