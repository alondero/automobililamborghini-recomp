#include "race_world.h"

/* Recovered USA start-up threads and ROM reads.
 *   BootMain        runtime 0x80000450  creates the idle thread
 *   BootIdleThread  runtime 0x800004C0  creates the main thread, then idles
 *   load_from_rom   runtime 0x80008208  copies data from the ROM and waits
 *   empty_scheduler_messages   runtime 0x80009920  empties the scheduler's messages
 *   controller_thread   runtime 0x800099FC  controller thread
 * The main thread itself is guest/boot_loader.c.
 * Evidence and contracts: docs/track-geometry-source.md. */

#define IDLE_THREAD 0x80091cd0u
#define IDLE_STACK 0x80091e80u
#define IDLE_ENTRY 0x800004c0u
#define MAIN_THREAD 0x80093e80u
#define MAIN_STACK 0x80094030u
#define MAIN_ENTRY 0x80000564u
#define STACK_SIZE 0x2000u
/* Nonzero keeps the main thread from starting. It is 0 in the ROM, and no code
 * that was found writes it. */
#define main_thread_held S32_AT(0x80088db8u)

#define ROM_QUEUE 0x80098748u
#define ROM_MESSAGES 0x80098870u
#define ROM_REQUEST 0x80098e80u
#define ROM_DONE 0x800987c8u
#define SCHEDULER_MESSAGES 0x80098788u
#define scheduler_messages_waiting S32_AT(SCHEDULER_MESSAGES + 8u)
#define SERIAL_MESSAGES 0x80098278u
#define SERIAL_BUFFER 0x80098290u
#define PAD_MESSAGES 0x80098240u                /* a controller read ended */
#define PAK_MESSAGES 0x80112658u                /* another serial transfer ended */
#define PAD_READ_DONE 0x10e1

enum { EVENT_SERIAL = 5 };
enum { MESSAGE_TASK_DONE = 2, MESSAGE_PADS = 5 };
enum { WAIT = 1 };

void __osInitialize_common_recomp(void);
void osCreateThread_recomp(u32 thread, s32 id, u32 entry, u32 argument, u32 stack, s32 priority);
void osStartThread_recomp(u32 thread);
void osSetThreadPri_recomp(u32 thread, s32 priority);
void osCreateMesgQueue_recomp(u32 queue, u32 messages, s32 count);
void osSetEventMesg_recomp(s32 event, u32 queue, s32 message);
s32 osSendMesg_recomp(u32 queue, void *message, s32 wait);
s32 osRecvMesg_recomp(u32 queue, void *message, s32 wait);
s32 osPiStartDma_recomp(u32 request, s32 priority, s32 to_rom, u32 rom, u32 target, u32 size, u32 done);
void start_cartridge_thread(s32 priority, u32 queue, u32 messages, s32 count);   /* starts the ROM reader */
void blank_picture(s32 black);
void drop_data_cache(u32 target, u32 size);       /* drops the range from the data cache */
void unpack_controller_replies(u32 records);                /* takes a controller read */
void empty_scheduler_messages(void);

#define BOOT __attribute__((noinline, section(".recomp_patch")))

BOOT void BootMain(void) {
    __osInitialize_common_recomp();
    blank_picture(1);
    osCreateThread_recomp(IDLE_THREAD, 1, IDLE_ENTRY, 0, IDLE_STACK + STACK_SIZE, 10);
    osStartThread_recomp(IDLE_THREAD);
}

BOOT void BootIdleThread(s32 argument) {
    (void)argument;
    start_cartridge_thread(150, ROM_QUEUE, ROM_MESSAGES, 8);
    osCreateThread_recomp(MAIN_THREAD, 3, MAIN_ENTRY, 0, MAIN_STACK + STACK_SIZE, 107);
    if (main_thread_held == 0) osStartThread_recomp(MAIN_THREAD);
    osSetThreadPri_recomp(0, 0);
    for (;;) {}
}

BOOT void load_from_rom(u32 rom, u32 target, u32 size) {
    drop_data_cache(target, size);
    osPiStartDma_recomp(ROM_REQUEST, 0, 0, rom, target, size, ROM_DONE);
    osRecvMesg_recomp(ROM_DONE, 0, WAIT);
    empty_scheduler_messages();
}

/* A long ROM read leaves messages behind. Finished tasks are still counted, but
 * the missed retraces are dropped. */
BOOT void empty_scheduler_messages(void) {
    s16 *message = 0;
    osSetEventMesg_recomp(EVENT_SERIAL, SERIAL_MESSAGES, PAD_READ_DONE);
    while (scheduler_messages_waiting != 0) {
        osRecvMesg_recomp(SCHEDULER_MESSAGES, &message, WAIT);
        switch (*message) {
        case MESSAGE_TASK_DONE:
            --tasks_in_flight;
            break;
        case MESSAGE_PADS:
            unpack_controller_replies((u32)controller_pads);
            pad_requests = 0;
            break;
        }
    }
}

/* Passes each finished serial transfer to the queue of its owner. The original
 * sends the address of its own copy of the message instead of the message. */
BOOT void controller_thread(s32 argument) {
    s32 message;
    (void)argument;
    osCreateMesgQueue_recomp(SERIAL_MESSAGES, SERIAL_BUFFER, 10);
    osSetEventMesg_recomp(EVENT_SERIAL, SERIAL_MESSAGES, PAD_READ_DONE);
    for (;;) {
        osRecvMesg_recomp(SERIAL_MESSAGES, &message, WAIT);
        osSendMesg_recomp(message == PAD_READ_DONE ? PAD_MESSAGES : PAK_MESSAGES, &message, 0);
    }
}
