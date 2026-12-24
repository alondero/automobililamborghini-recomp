#ifndef LAMBO_TELEMETRY_H
#define LAMBO_TELEMETRY_H

/* What the physics did to one human car in its last game update. The host fills
 * it and copies it out, so a reader never holds a game record. Every field is one
 * 32-bit word: the same declaration serves host code and MIPS mods. Fields are
 * append-only. Units, signs and timing: docs/physics-telemetry.md. */
#include <stdint.h>

typedef struct LamboWheelTelemetry {
    int32_t grounded;       /* 1 when the wheel touches the ground */
    int32_t surface;        /* the game's surface number; 0 is asphalt */
    float load;             /* 1 for a car at rest on level ground */
    float suspension;       /* -1 fully extended, 1 fully compressed */
    float roll_rate;        /* the game's wheel rate; 14.694 for each unit of road speed */
    float tire_grip;        /* falls with wear */
    float slip;             /* share of the sideways slip that the tire let go, 0 to 1 */
    float spin;             /* drive beyond the traction, 0 to 10; rear wheels only */
} LamboWheelTelemetry;

typedef struct LamboVehicleTelemetry {
    uint32_t update;        /* counts this player's updates; unchanged means no new sample */
    int32_t speed;          /* as the speedometer shows it */
    float forward_speed, side_speed, vertical_speed;    /* world units per update */
    float yaw_rate;         /* radians per update */
    int32_t engine_speed;   /* revolutions per minute */
    int32_t gear;           /* 0 is neutral */
    float throttle;         /* 0 to 1 */
    float brake;            /* 0 to 1 */
    int32_t steering;       /* degrees */
    int32_t wall_corners;   /* corners of the car that touched a wall */
    float wall_impact;      /* speed into the wall, world units per update */
    float wall_slide;       /* speed along the wall, always positive */
    LamboWheelTelemetry wheel[4];   /* two steered front wheels, two driven rear wheels */
} LamboVehicleTelemetry;

#endif
