#ifndef LAMBO_GUEST_GAME_CONSTANTS_H
#define LAMBO_GUEST_GAME_CONSTANTS_H

/* Values of the shared state in guest_globals.h and race_records.h. Each is
 * named after what the code does with it. */

/* game_state. A state is set up first and then runs: the running state is one
 * more. A menu screen that leaves the menus asks for the negative number. */
enum {
    STATE_LOGO = 1, STATE_TITLE = 3, STATE_MENU = 5, STATE_RACE = 7, STATE_RACE_RESULTS = 9,
    STATE_CHAMPIONSHIP_RESULTS = 11, STATE_PAK = 13, STATE_SPLIT_RESULTS = 15,
    RUNNING = 1
};

/* race_mode */
enum { MODE_TIME_TRIAL = 0, MODE_ARCADE = 1, MODE_SINGLE_RACE = 2, MODE_CHAMPIONSHIP = 3, MODE_DEMO = 4 };

#define NO_OBJECT (-1)                          /* ends an object or part list */

/* race_phase */
enum {
    PHASE_MENUS = -1,
    PHASE_INTRO = 0,            /* the camera flies to the car */
    PHASE_LEAVING = 1,          /* fades out, back to the menus */
    PHASE_COUNTDOWN = 2,
    PHASE_RACING = 3,
    PHASE_TIME_OUT = 4,         /* arcade: no player finished in time; back to the menus */
    PHASE_FINISHED = 5,         /* results or the next round follow */
};

/* pause_menu */
/* The original has a 3 that nothing sets. PAUSE_WATCH is the port's: the replay or the photo mode. */
enum { PAUSE_OFF = 0, PAUSE_MENU = 1, PAUSE_VIEW = 2, PAUSE_WATCH = 4 };

/* Racer.status */
enum { RACER_RUNNING = 0, RACER_FINISHED = 1, RACER_TIMED_OUT = 2, RACER_ENTERING_PIT = 3 };

/* Racer.pit_view: a pit stop, from the lane to the road. Also moves the camera. */
enum { PIT_VIEW_OFF = 0, PIT_VIEW_IN = 1, PIT_VIEW_BOX = 2, PIT_VIEW_OUT = 3 };
#define PIT_CAMERA_HEADING 60
#define PIT_CAMERA_HEADING_REVERSED 120
#define PIT_CAMERA_DISTANCE 900
#define PIT_CAMERA_DISTANCE_SPLIT 1200          /* two players */
#define PIT_BOXES 3                             /* box 1 is the player's when one plays */

/* Vehicle.channel. Players have 1 to 4 and computer cars the ones after. */
#define PLAYERS_MOST 4
#define CHANNEL_BANNER 13
#define CHANNEL_SCENERY 14

/* control_scheme */
enum { SCHEME_EMPTY = 0, SCHEME_CONTROLLER = 1, SCHEME_WHEEL = 2 };

/* Buttons of a controller. */
#define BUTTON_A 0x8000
#define BUTTON_B 0x4000
#define BUTTON_Z 0x2000
#define BUTTON_START 0x1000
#define PAD_UP 0x0800
#define PAD_DOWN 0x0400
#define PAD_LEFT 0x0200
#define PAD_RIGHT 0x0100
#define BUTTON_L 0x0020
#define BUTTON_R 0x0010
#define BUTTON_C_UP 0x0008
#define BUTTON_C_DOWN 0x0004
#define BUTTON_C_LEFT 0x0002
#define BUTTON_C_RIGHT 0x0001
#define BUTTONS_CONFIRM (BUTTON_A | BUTTON_START)
#define BUTTONS_THROTTLE (BUTTON_A | BUTTON_Z)

/* Vehicle.flags: how the scene builder treats an object. */
#define OBJECT_FIXED 0x001              /* drawn, in the first object list */
#define OBJECT_MOVING 0x002             /* drawn, in the second object list */
#define OBJECT_AT_PARENT 0x004          /* uses the parent's place and matrices: a car's reflection */
#define CAR_IN_RACE 0x008               /* its model has eight levels of detail */
#define OBJECT_TEXTURE_WINDOW 0x010     /* moves over its texture */
#define OBJECT_REFLECTION 0x020         /* loads the surroundings as its texture */
#define OBJECT_MATRICES 0x040           /* owns a block of 32 matrix rows: a car's shadow */
#define OBJECT_TRACK 0x200              /* draws the segments of the track */
#define OBJECT_ALWAYS_DRAWN 0x400       /* at any distance and in any direction */
#define OBJECT_BANNER 0x800             /* the banner over the finish line */
#define OBJECT_ATTACHED (OBJECT_AT_PARENT | OBJECT_MATRICES)

/* Part.flags */
#define PART_PUSH 0x01                  /* its first matrix goes on top of the stack */
#define PART_POP 0x02
#define PART_DETAIL 0x04                /* its mesh has eight levels of detail */
#define PART_MOVE 0x08                  /* its offset and tilt_angle apply */
#define PART_STEER 0x10                 /* steer_angle applies */
#define PART_ROLL 0x20                  /* roll_angle applies */
#define PART_HIDDEN 0x40

/* Vehicle.brake_latch: updates the brakes are on, and the hand brake. */
#define BRAKE_LATCH_COUNT 0x7fff
#define HAND_BRAKE 0x8000

/* Vehicle.turns: axes that take the stored sine and cosine, not the angle. */
#define PAIR_PITCH 0x08
#define PAIR_FACING 0x10
#define PAIR_ROLL 0x20

#endif
