#ifndef LAMBO_GUEST_MESSAGE_QUEUES_H
#define LAMBO_GUEST_MESSAGE_QUEUES_H

#include "types.h"

/* A queue of the console library, and the queues more than one source uses.
 * Every finished serial transfer first reaches SERIAL_MESSAGES; the controller
 * thread in guest/boot_threads.c passes it on to one of the two after it. */
typedef struct {
    u32 readers, writers;                       /* threads that wait */
    s32 count, first, size;
    u32 messages;
} MessageQueue;
_Static_assert(sizeof(MessageQueue) == 0x18, "MessageQueue");

#define SCHEDULER_MESSAGES 0x80098788u          /* retraces and finished tasks, for the game thread */
#define SCHEDULER_MESSAGE_BUFFER 0x800988b8u
#define SERIAL_MESSAGES 0x80098278u
#define SERIAL_MESSAGE_BUFFER 0x80098290u
#define PAD_MESSAGES 0x80098240u                /* a controller read ended */
#define PAD_MESSAGE_BUFFER 0x80098258u
#define PAK_MESSAGES 0x80112658u                /* another serial transfer ended */
#define PAK_MESSAGE_BUFFER 0x80112678u
#define ROM_MESSAGES 0x800987c8u                /* a read from the ROM ended */
#define ROM_MESSAGE_BUFFER 0x800988e0u

/* Kinds of messages from the scheduler and the pad thread. */
enum { MESSAGE_RETRACE = 1, MESSAGE_TASK_DONE = 2, MESSAGE_RESET = 4, MESSAGE_PADS = 5 };

#define OS_EVENT_SI 5                           /* a serial transfer ended */
#define PAD_READ_DONE 4321                      /* sent with it during a controller read */
#define pak_event_message U32_AT(0x80112670u)   /* sent with that event during Controller Pak work */

/* RSP programs that both task senders use. */
#define RSP_BOOT_CODE 0x80086a90u
#define RSP_BOOT_CODE_END 0x80086b60u

#endif
