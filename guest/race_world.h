#ifndef LAMBO_GUEST_RACE_WORLD_H
#define LAMBO_GUEST_RACE_WORLD_H

#include "guest_globals.h"
#include "race_seam.h"

/* The track, race times and services of the race core: race setup, race
 * cameras, engine, wall collision and track triggers. Shared globals and the
 * race tables are in guest_globals.h, record layouts in race_records.h.
 * Evidence: docs/race-core-source.md. */

/* Track data. A waypoint is x, z, width; a route is a run of waypoints with
 * links to the previous and next route and to the pit lane. */
typedef struct {
    f32 x, z;
    s16 width;
    s16 event;              /* docs/track-triggers-source.md */
    u8 unknown_0c[4];
} Waypoint;
_Static_assert(sizeof(Waypoint) == 0x10, "Waypoint stride");
#define waypoints ((Waypoint *)U32_AT(0x800bf1c8u))
typedef struct {
    s16 x, y, z;
    u8 unknown_06[6];
    u8 color[3];            /* also lights the cars, docs/race-helpers-source.md */
    u8 unknown_0f;
} TrackVertex;
_Static_assert(sizeof(TrackVertex) == 0x10, "TrackVertex stride");
#define track_vertices ((TrackVertex *)U32_AT(0x800bf1c0u))
/* One triangle of the collision surface. */
typedef struct {
    u16 vertex[3];
    s16 neighbor[3];        /* across edges 0-1, 1-2 and 2-0; negative at a wall */
    s16 track_row;          /* the vertices are relative to this row's origin */
    s16 field_0e;           /* nonzero takes no skid marks */
} Sector;
_Static_assert(sizeof(Sector) == 0x10, "Sector stride");
#define sectors ((Sector *)U32_AT(0x800bf1c4u))
typedef struct {
    s16 first, last;
    s16 previous, next;
    s16 pit_forward, pit_reverse;
    s16 start_percent, length_percent;
} Route;
_Static_assert(sizeof(Route) == 0x10, "Route stride");
#define routes ((Route *)0x80121750u)
#define surface_grip S16S(0x8008946cu)
#define front_tire_new(row, difficulty) F32_AT(0x8013e290u + (u32)((s32)(row) * 8 + (s32)(difficulty) * 4))
#define rear_tire_new(row, difficulty) F32_AT(0x8013e2d0u + (u32)((s32)(row) * 8 + (s32)(difficulty) * 4))
typedef struct {
    f32 x, y, z, heading;
} PitPlace;
#define pit_place(circuit, index) \
    ((PitPlace *)(0x801e9eccu + (u32)((s32)(circuit) * 0x30 + (s32)(index) * 0x10)))

/* A race time; fields 1 to 3 are minutes, seconds and sixtieths. */
typedef struct {
    s16 field[4];
} RaceTime;

/* The time tables. A player is a channel less one. */
#define race_times ((RaceTime *)0x80098cb0u)
#define total_times ((RaceTime *)0x80098e60u)
#define lap_time(player, lap) \
    ((RaceTime *)(0x800988e8u + (u32)((s32)(player) * 0xf0 + (s32)(lap) * 8)))
#define round_time(player, round) \
    ((RaceTime *)(0x80098cd8u + (u32)((s32)(player) * 0x60 + (s32)(round) * 8)))

/* Race state. */
#define MODE_TIME_TRIAL 0
#define MODE_ARCADE 1
#define MODE_SINGLE_RACE 2
#define MODE_CHAMPIONSHIP 3
#define MODE_DEMO 4

/* Values of notice, and sounds of the race. */
#define NOTICE_WRONG_WAY 2
#define NOTICE_CHECKPOINT 7
#define NOTICE_FINAL_LAP 15
#define NOTICE_LOW_FUEL 17
#define NOTICE_NO_FUEL 18
#define SOUND_WRONG_WAY 14
#define SOUND_LOW_FUEL 15
#define SOUND_WINNER 23
#define SOUND_CHECKPOINT 43
#define FULL_PITCH 0x7fff
#define CENTER_PAN 64

/* The original converts these floats to an unsigned word, which saturates a
 * negative value to all ones. */
static inline s32 to_unsigned(f32 value) {
    const s32 truncated = (s32)value;
    return truncated < 0 ? -1 : truncated;
}

/* Ordered game services, named by the current recomp's symbol table. */
f32 func_80010ED4(s32 channel);
s32 func_80014100(s32 vehicle, s32 sector, f32 x, f32 z);
s32 func_80014AC0(s32 a, s32 b, s32 c);  /* local_x, local_z is outside edge a-b */
void func_80014390(void);   /* ground height under local_x, local_z into local_y */
/* Allocates a scene object and its parts; the new index, or -1 when full. */
s32 func_80011F70(u32 model, s32 flags, s32 channel, s32 category, u32 texture, s32 parent,
                  f32 x, f32 y, f32 z, s32 rotation_x, s32 rotation_y, s32 rotation_z);
void func_80014D50(s32 vehicle, s32 block);
void func_800170C4(s32 vehicle);
void func_8001EC1C(s16 vehicle);
void func_8002AE94(s32 event, s32 crossed);
void func_80037780(s32 vehicle);
void func_80037BC0(s32 vehicle);
f32 func_80037F5C(f32 along, f32 across); /* angle in degrees, 0..360 */
s32 func_8005A7B0(s32 sector);
void func_8005AC84(s32 vehicle);
void func_800671F8(s32 voice, s32 bank, f32 pitch, s32 volume, s32 priority);
void func_80067328(s32 voice, s32 echo);

/* Host seams, src/lambo_race_seams.cpp. Meaning and order:
 * docs/race-core-source.md. */
void lambo_race_seam(s32 request);
f32 lambo_race_camera_distance(f32 authored);
f32 lambo_race_camera_height(f32 authored);
s32 lambo_race_grid_slot(s32 entrant, s32 authored);
s32 lambo_scene_row_residual(u32 row_address, u32 axis);
s32 lambo_race_roster(void);    /* nonzero when the host filled the roster */

#endif
