/* Recovered USA Rumble Pak motor control, runtime 0x80069BA0..0x80069F18. The
 * game never links this file: the port runs its host versions of these four
 * functions (src/libultra_stubs.c). It records what the ROM does.
 * Evidence: docs/system-library-source.md. */

typedef signed int s32;
typedef unsigned int u32;
#define WORD_AT(address) (*(u32 *)(address))

#define PORTS 4
#define rumble_present ((s32 *)0x80110f08u)
#define motor_running ((s32 *)0x80110f18u)
#define strength ((u32 *)0x80110f28u)       /* requested, 0 to 80 */
#define pulse ((u32 *)0x80110f38u)          /* a full one starts the motor */
#define pak_queue WORD_AT(0x80110d60u)
#define rumble_record(port) (0x80110d68u + (u32)((s32)(port) * 0x68))

#define STRONGEST 80u
#define ALWAYS_ON 71u                       /* from here the motor never stops */
#define WEAKEST 6u                          /* below this the request means stop */
#define FULL_PULSE 256u
#define NO_CONTACT 4                        /* the driver could not reach the pack */

#define OS_EVENT_SI 5
#define RUMBLE_QUEUE 0x80112658u
#define PAD_QUEUE 0x80098278u
#define PAD_MESSAGE 4321

void osSetEventMesg(s32 event, u32 queue, s32 value);
s32 func_8007AF60(u32 queue, u32 rumble, s32 port);     /* opens a Rumble Pak */
s32 func_8007AC78(u32 rumble);                          /* motor on */
s32 func_8007AB10(u32 rumble);                          /* motor off */

/* Starts the motor of a port. */
void func_8006A7A0(s32 port) {
    if (rumble_present[port] == 0) return;
    if (func_8007AC78(rumble_record(port)) != NO_CONTACT) motor_running[port] = 1;
}

/* Stops it. */
void func_8006A82C(s32 port) {
    if (rumble_present[port] == 0) return;
    if (func_8007AB10(rumble_record(port)) != NO_CONTACT) motor_running[port] = 0;
}

/* Asks for a strength. The next updates carry it out. */
void func_8006A8B4(s32 port, u32 requested) {
    if (rumble_present[port] == 0) return;
    strength[port] = requested > STRONGEST ? STRONGEST : requested;
}

static void drive_motor(s32 port) {
    const u32 now = strength[port];
    if (now >= ALWAYS_ON) {
        if (motor_running[port] == 0) func_8006A7A0(port);
    } else if (now < WEAKEST) {
        func_8007AF60(pak_queue, rumble_record(port), port);
        func_8006A82C(port);
        strength[port] = 0;
    } else if (pulse[port] >= FULL_PULSE) {
        pulse[port] -= FULL_PULSE;
        if (motor_running[port] == 0) func_8006A7A0(port);
    } else {
        pulse[port] += (now * now * now >> 9) + 4;
        if (motor_running[port] != 0) func_8006A82C(port);
    }
}

/* Every update: the motor has one strength, so short pulses make the weaker
 * ones. A stronger request fills the pulse counter faster. */
void func_8006A910(void) {
    osSetEventMesg(OS_EVENT_SI, RUMBLE_QUEUE, (s32)WORD_AT(0x80112670u));
    for (s32 port = 0; port < PORTS; ++port)
        if (rumble_present[port] != 0 && strength[port] != 0) drive_motor(port);
    osSetEventMesg(OS_EVENT_SI, PAD_QUEUE, PAD_MESSAGE);
}
