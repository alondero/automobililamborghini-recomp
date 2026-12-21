#ifndef LAMBO_GUEST_RACE_AI_H
#define LAMBO_GUEST_RACE_AI_H

/* USA guest layouts for the race/AI control body at 0x8002C77C. These are
 * big-endian MIPS layouts, compiled for the guest and never cast over host
 * RDRAM. Unknown fields retain neutral names. Relocated racer/vehicle tables
 * use the port's expanded race-field storage at 0x80902000 / 0x80910000. */
typedef signed char s8;
typedef unsigned char u8;
typedef signed short s16;
typedef unsigned short u16;
typedef signed int s32;
typedef unsigned int u32;
typedef signed long long s64;
typedef float f32;
typedef double f64;

/* Offset-based guest field access keeps the original byte layout explicit,
 * including negative offsets used by unrolled table walks. */
#define GUEST_FIELD(base, type, offset) \
    (*(type)((u8 *)(u32)(base) + (s32)(offset)))

typedef struct {
    u8 unknown_00[2];
    s16 field_02;
    s16 field_04;
    s16 field_06;
    u8 unknown_08[4];
    s16 range_index;   /* +0x0C: current range row */
    s16 waypoint;      /* +0x0E: current waypoint index */
    u8 unknown_10[4];
    f32 field_14;
    f32 field_18;
    u8 unknown_1c[16];
    s16 field_2c;
    s16 field_2e;
    s16 field_30;
    s16 field_32;
    s16 field_34;
    u8 unknown_36[14];
    s16 field_44;
    u8 unknown_46[10];
    s16 field_50;
    u8 unknown_52[46];
    s16 field_80;
    u8 unknown_82[2];
} RaceRacer;
_Static_assert(sizeof(RaceRacer) == 0x84, "racer stride");
_Static_assert(__builtin_offsetof(RaceRacer, range_index) == 0x0c, "racer range");
_Static_assert(__builtin_offsetof(RaceRacer, waypoint) == 0x0e, "racer waypoint");
_Static_assert(__builtin_offsetof(RaceRacer, field_14) == 0x14, "racer field 14");
_Static_assert(__builtin_offsetof(RaceRacer, field_18) == 0x18, "racer field 18");
_Static_assert(__builtin_offsetof(RaceRacer, field_44) == 0x44, "racer limit");
_Static_assert(__builtin_offsetof(RaceRacer, field_50) == 0x50, "racer field 50");
_Static_assert(__builtin_offsetof(RaceRacer, field_80) == 0x80, "racer event field");

typedef struct {
    u8 unknown_00[0x0c];
    f32 field_0c;
    f32 field_10;
    f32 field_14;
    f32 field_18;
    u8 unknown_1c[8];
} RaceCheckpoint;
_Static_assert(sizeof(RaceCheckpoint) == 0x24, "checkpoint stride");

typedef struct {
    s16 first_waypoint;
    s16 last_waypoint;
    s16 previous_range;
    s16 next_range;
    u8 unknown_08[8];
} RaceRange;
_Static_assert(sizeof(RaceRange) == 0x10, "range stride");

typedef struct {
    f32 x;
    f32 z;
    s16 width_half;    /* +0x08: consumers use half of this stored scalar */
    s16 event_code;    /* +0x0A: waypoint event code */
    u8 unknown_0c[4];
} RaceWaypoint;
_Static_assert(sizeof(RaceWaypoint) == 0x10, "waypoint stride");

/* Addresses below are USA runtime guest addresses. Racer and vehicle accesses
 * use the relocated tables; all other storage keeps its native ROM address. */
#define race_channel (*(s16 *)0x800ce6aau)
#define race_difficulty (*(s16 *)0x800ce79cu)
#define race_circuit (*(s16 *)0x800ce794u)
#define race_field_size (*(s16 *)0x800ce7acu)
#define update_vehicle_index (*(s16 *)0x80098398u)
#define steering_work (*(s16 *)0x80098694u)

#define race_racer_at(index) ((u8 *)0x80902000u + (u32)(index) * 0x84u)
#define race_vehicle_at(index) ((u8 *)0x80910000u + (u32)(index) * 0x10cu)
#define race_body_map ((s16 *)0x80901100u)
#define race_checkpoints_addr 0x800983c0u
#define race_ranges_addr 0x80121750u
#define race_point_table (*(u32 *)0x800bf1c8u)

#define D_8009869C (*(s16 *)0x8009869cu)
#define D_800986A0 (*(s16 *)0x800986a0u)
#define D_800986C8 (*(s16 *)0x800986c8u)
#define D_800986D8 (*(s16 *)0x800986d8u)
#define D_800986F8 (*(s16 *)0x800986f8u)
#define D_8009870A (*(s16 *)0x8009870au)
#define D_80098730 (*(s16 *)0x80098730u)
#define D_80098830 (*(s16 *)0x80098830u)
#define D_800CE688 (*(s16 *)0x800ce688u)
#define D_800CE68A (*(s16 *)0x800ce68au)
#define D_800CE68C (*(s16 *)0x800ce68cu)
#define D_800CE6A4 (*(s16 *)0x800ce6a4u)
#define D_800CE6B4 (*(s16 *)0x800ce6b4u)
#define D_800CE7A8 (*(s16 *)0x800ce7a8u)

#define D_FLT_8008DD98 (*(f32 *)0x8008dd98u)
#define D_FLT_8008DDB8 (*(f32 *)0x8008ddb8u)
#define D_FLT_8008DDBC (*(f32 *)0x8008ddbcu)
#define D_FLT_8009884C (*(f32 *)0x8009884cu)
#define D_FLT_800988D8 (*(f32 *)0x800988d8u)
#define D_FLT_800988E4 (*(f32 *)0x800988e4u)
#define D_FLT_80098CD0 (*(f32 *)0x80098cd0u)
#define D_FLT_80098E58 (*(f32 *)0x80098e58u)
#define D_FLT_80098EC0 (*(f32 *)0x80098ec0u)
#define D_FLT_80098EF0 (*(f32 *)0x80098ef0u)
#define D_FLT_80099190 (*(f32 *)0x80099190u)
#define D_FLT_800A2BB0 (*(f32 *)0x800a2bb0u)
#define D_FLT_800A2BB8 (*(f32 *)0x800a2bb8u)
#define D_FLT_800A2BBC (*(f32 *)0x800a2bbcu)
#define D_FLT_800A2BC4 (*(f32 *)0x800a2bc4u)
#define D_FLT_800A2BD4 (*(f32 *)0x800a2bd4u)
#define D_FLT_800CE788 (*(f32 *)0x800ce788u)
#define D_FLT_800CE790 (*(f32 *)0x800ce790u)
#define D_FLT_800CE798 (*(f32 *)0x800ce798u)
#define D_FLT_800CE7A0 (*(f32 *)0x800ce7a0u)
#define D_FLT_800CE7C0 (*(f32 *)0x800ce7c0u)
#define D_FLT_800CE7C8 (*(f32 *)0x800ce7c8u)

#define D_DBL_8008DD78 (*(f64 *)0x8008dd78u)
#define D_DBL_8008DD80 (*(f64 *)0x8008dd80u)
#define D_DBL_8008DD88 (*(f64 *)0x8008dd88u)
#define D_DBL_8008DD90 (*(f64 *)0x8008dd90u)
#define D_DBL_8008DDA0 (*(f64 *)0x8008dda0u)
#define D_DBL_8008DDA8 (*(f64 *)0x8008dda8u)
#define D_DBL_8008DDB0 (*(f64 *)0x8008ddb0u)
#define D_DBL_8008DDC0 (*(f64 *)0x8008ddc0u)
#define D_DBL_8008DDC8 (*(f64 *)0x8008ddc8u)
#define D_DBL_8008DDD0 (*(f64 *)0x8008ddd0u)
#define D_DBL_8008DDD8 (*(f64 *)0x8008ddd8u)
#define D_DBL_8008DDE0 (*(f64 *)0x8008dde0u)
#define D_DBL_8008DDE8 (*(f64 *)0x8008dde8u)
#define D_DBL_8008DDF0 (*(f64 *)0x8008ddf0u)
#define D_DBL_8008DDF8 (*(f64 *)0x8008ddf8u)

/* Ordered game services called by the recovered body. */
void func_80029DCC(void);
void func_8002A070(void);
f32 func_80037F5C(f32, f32);
void func_80066F84(s32 sound, f32 volume, s32 pitch, s32 pan, s32 unused);
f32 func_80075720(f32);
f32 func_80075730(f32);
f32 func_800758F0(f32);
u32 lambo_ai_maneuver_cap_query(void);

#endif
