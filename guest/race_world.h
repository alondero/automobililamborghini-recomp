#ifndef LAMBO_GUEST_RACE_WORLD_H
#define LAMBO_GUEST_RACE_WORLD_H

#include "race_text.h"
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
#define waypoints (*(Waypoint **)0x800bf1c8u)
typedef struct {
    s16 x, y, z;
    u8 unknown_06[6];
    u8 color[3];            /* also lights the cars, docs/race-helpers-source.md */
    u8 unknown_0f;
} TrackVertex;
_Static_assert(sizeof(TrackVertex) == 0x10, "TrackVertex stride");
#define track_vertices (*(TrackVertex **)0x800bf1c0u)
/* One triangle of the collision surface. */
typedef struct {
    u16 vertex[3];
    s16 neighbor[3];        /* across edges 0-1, 1-2 and 2-0; negative at a wall */
    s16 segment;            /* the vertices are relative to this one's origin */
    s16 surface;            /* index into its materials; nonzero takes no skid marks */
} Sector;
_Static_assert(sizeof(Sector) == 0x10, "Sector stride");
#define sectors (*(Sector **)0x800bf1c4u)
typedef struct {
    s16 first, last;
    s16 previous, next;
    s16 pit_forward, pit_reverse;
    s16 start_percent, length_percent;
} Route;
_Static_assert(sizeof(Route) == 0x10, "Route stride");
#define routes ((Route *)0x80121750u)
#define SEGMENT_POINTS 16
#define VISIBLE_SEGMENTS 10
#define NO_SEGMENT (-1)
/* A stretch of track. The three display lists are road, walls and far scenery. */
typedef struct {
    u8 unknown_00[4];
    u32 road;
    u32 walls;
    u32 scenery;
    s16 origin_x;
    s16 origin_z;
    s16 material[6];        /* Vehicle.wheel_surface, by Sector.surface */
    s16 points[SEGMENT_POINTS];         /* its outline, in track_vertices */
} TrackSegment;
_Static_assert(sizeof(TrackSegment) == 0x40, "segment stride");
_Static_assert(__builtin_offsetof(TrackSegment, origin_x) == 0x10, "segment origin");
_Static_assert(__builtin_offsetof(TrackSegment, material) == 0x14, "segment materials");
_Static_assert(__builtin_offsetof(TrackSegment, points) == 0x20, "segment points");
#define track_segments (*(TrackSegment **)0x800bf1d0u)
/* The segments that may be seen from one segment; negative entries are empty. */
typedef struct {
    s16 segment[VISIBLE_SEGMENTS];
} VisibilityRow;
_Static_assert(sizeof(VisibilityRow) == 0x14, "VisibilityRow stride");
#define visibility_rows (*(VisibilityRow **)0x800ce678u)

/* A place on the starting grid. */
typedef struct {
    s32 x, y, z;
    s32 heading;            /* degrees */
    s16 unknown_10;
    s16 sector;
    s32 route;
    s16 unknown_18;
    s16 waypoint;
} StartRecord;
_Static_assert(sizeof(StartRecord) == 0x1c, "StartRecord stride");
/* An ambient light and two directional ones, as the RSP takes them. */
typedef struct {
    u8 ambient[3];
    u8 unknown_03;
    u8 ambient_copy[3];
    u8 unknown_07;
    u8 first[3];
    u8 unknown_0b;
    u8 first_copy[3];
    u8 unknown_0f;
    u8 first_direction[3];
    u8 unknown_13[5];
    u8 second[3];
    u8 unknown_1b;
    u8 second_copy[3];
    u8 unknown_1f;
    u8 second_direction[3];
    u8 unknown_23[5];
} SceneLights;
_Static_assert(sizeof(SceneLights) == 0x28, "lights stride");

/* Light, sun and fog. Vehicle.light picks a row: 1 in a tunnel, plus 2 with
 * three or four players. */
typedef struct {
    u32 lights;             /* SceneLights */
    f32 sun_along_x, sun_along_z;
    s16 sun_x, sun_z;
    s16 sun_degrees;
    s16 near_fog, far_fog;
    u8 fog_color[3];
    u8 unknown_19[3];
} Environment;
_Static_assert(sizeof(Environment) == 0x1c, "Environment stride");
/* The start of a circuit's data. Its fields fill it without a gap. */
#define START_RECORDS 16        /* 8 forward, then 8 in reverse */
#define ENVIRONMENTS 4
#define SKY_ROWS 2
#define SKY_TILES 8             /* around the horizon */
typedef struct {
    TrackSegment *segment_list;
    VisibilityRow *visibility_list;
    Waypoint *waypoint_list;
    Sector *sector_list;
    TrackVertex *vertex_list;
    StartRecord starts[START_RECORDS];
    Environment environments[ENVIRONMENTS];
    u32 reflection_images[2];       /* outside and inside a tunnel */
    u32 reflection_palettes[2];
    u32 sky_textures[SKY_ROWS][SKY_TILES];
} TrackHeader;
_Static_assert(__builtin_offsetof(TrackHeader, starts) == 0x14, "track starts");
_Static_assert(__builtin_offsetof(TrackHeader, environments) == 0x1d4, "track environments");
_Static_assert(__builtin_offsetof(TrackHeader, reflection_images) == 0x244, "track reflections");
_Static_assert(__builtin_offsetof(TrackHeader, sky_textures) == 0x254, "track sky");
_Static_assert(sizeof(TrackHeader) == 0x294, "TrackHeader size");

/* The plan of a car by vehicle category: four points each, relative to its
 * centre. Corners and contacts 2 and 3 are the nose. */
typedef struct {
    f32 wheels_x[4], wheels_z[4];
    f32 corners_x[4], corners_z[4];     /* against walls */
    f32 contacts_x[4], contacts_z[4];   /* against other cars */
} CarShape;
_Static_assert(sizeof(CarShape) == 0x60, "CarShape stride");
#define car_shapes ((const CarShape *)0x8013e310u)
typedef struct {
    s16 category;
    u8 unknown_02[2];
    u32 texture;
    const ModelPart *body;          /* the first four parts are the wheels */
    const ModelPart *reflection;
    u32 menu_texture;
    u32 menu_shadow;
} CarModel;
_Static_assert(sizeof(CarModel) == 0x18, "CarModel stride");
#define car_models ((const CarModel *)0x8013d490u)
/* The wheels' side offset in physics, the same for every car, and the share of
 * a new tire's grip that wear cannot go below, by difficulty. */
#define wheel_offset_x ((f32 *)0x80089110u)
#define tire_floor ((f32 *)0x8008930cu)
#define surface_grip S16S(0x8008946cu)
#define front_tire_new(row, difficulty) F32_AT(0x8013e290u + (u32)((s32)(row) * 8 + (s32)(difficulty) * 4))
#define rear_tire_new(row, difficulty) F32_AT(0x8013e2d0u + (u32)((s32)(row) * 8 + (s32)(difficulty) * 4))
typedef struct {
    f32 x, y, z, heading;
} PitPlace;
#define pit_place(circuit, index) \
    ((PitPlace *)(0x801e9eccu + (u32)((s32)(circuit) * 0x30 + (s32)(index) * 0x10)))

/* A race time. A tick is a sixtieth of a second. */
enum { HOURS, MINUTES, SECONDS, TICKS };
typedef struct {
    s16 part[4];
} RaceTime;

/* The time tables. A player is a channel less one. */
#define race_times ((RaceTime *)0x80098cb0u)
#define total_times ((RaceTime *)0x80098e60u)
#define lap_time(player, lap) \
    ((RaceTime *)(0x800988e8u + (u32)((s32)(player) * 0xf0 + (s32)(lap) * 8)))
#define round_time(player, round) \
    ((RaceTime *)(0x80098cd8u + (u32)((s32)(player) * 0x60 + (s32)(round) * 8)))
#define lap_clock ((RaceTime *)0x80098768u)
#define last_lap ((RaceTime *)0x800987a8u)
#define own_best ((RaceTime *)0x800987f8u)
#define own_best_ticks S32S(0x80098820u)
#define pit_clocks ((RaceTime *)0x80098850u)        /* run while the pit view is on */
#define best_lap (*(RaceTime *)0x80098838u)         /* the record to beat */
#define place_counts(player) S16S(0x80098ed0u + (u32)((s32)(player) * 8))

/* Arcade time awards in seconds, by checkpoint, then difficulty and direction. */
#define arcade_award(circuit, checkpoint, column) \
    S16_AT(0x801212d0u + (u32)((s32)(circuit) * 0x20 + (s32)(checkpoint) * 8 + (s32)(column) * 2))
/* First camera distance of a view, by player count; column 5 is the
 * side-by-side two-player layout. */
#define default_distance(view, column) \
    S16_AT(0x8013e610u + (u32)((s32)(view) * 12 + (s32)(column) * 2))

/* Values of notice, and sounds of the race. */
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
f32 ground_brightness(s32 channel);
s32 track_sector(s32 vehicle, s32 sector, f32 x, f32 z);
s32 inside_triangle_edge(s32 a, s32 b, s32 c);  /* local_x, local_z is outside edge a-b */
void find_ground_height(void);   /* ground height under local_x, local_z into local_y */
/* Allocates a scene object and its parts; the new index, or -1 when full. */
s32 spawn_object(u32 model, s32 flags, s32 channel, s32 category, u32 texture, s32 parent,
                  f32 x, f32 y, f32 z, s32 rotation_x, s32 rotation_y, s32 rotation_z);
void fit_shadow_to_ground(s32 vehicle, s32 block);
void move_vehicle(s32 vehicle);
void update_vehicle_physics(s16 vehicle);
void handle_track_trigger(s32 event, s32 crossed);
void turn_point_with_car(s32 vehicle);
void pose_car_on_ground(s32 vehicle);
f32 direction_degrees(f32 along, f32 across); /* angle in degrees, 0..360 */
s32 find_wall(s32 sector);
void collide_with_walls(s32 vehicle);
void change_sound(s32 voice, s32 bank, f32 pitch, s32 volume, s32 priority);
void set_sound_echo(s32 voice, s32 echo);

#endif
