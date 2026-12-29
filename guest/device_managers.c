#include "game_flow.h"

/* Recovered USA threads and state that stand between the game and the video and
 * cartridge hardware, runtime 0x800734E0..0x80073668, 0x80078D50, 0x8007D890,
 * 0x8007E110..0x8007E438, 0x8007E600..0x8007E6D0, 0x80085510 and 0x80085910.
 * None of these functions touches a device register: those parts of the library
 * are kept as reference source in guest/os.
 * Evidence and contracts: docs/device-code-source.md. */

/* What one frame shows. The library keeps two: the one on the screen and the
 * one that replaces it at the next retrace. */
typedef struct {
    u16 changes;
    u16 retraces;                   /* between two messages to the client */
    u32 framebuffer;
    u32 mode;
    u32 control;
    u32 queue;                      /* the client's, or 0 */
    u32 message;
} VideoState;
#define video_shown (*(VideoState **)0x8008d1a0u)
#define video_next (*(VideoState **)0x8008d1a4u)
#define VIDEO_FRAMEBUFFER 0x10      /* changes: a buffer was set */

/* The part both manager threads share; `argument` of their entry points. */
typedef struct {
    u32 started;
    u32 thread;
    u32 commands;                   /* message queue */
    u32 events;                     /* message queue */
    u32 bus_free;                   /* message queue holding one message */
    u32 start_transfer, start_handle_transfer;
} Manager;
#define cartridge_manager (*(Manager *)0x8008d0a0u)
#define video_manager (*(Manager *)0x8008d1e0u)

#define CARTRIDGE_THREAD 0x8011b3e0u
#define CARTRIDGE_STACK 0x8011b590u
#define CARTRIDGE_ENTRY 0x8007dc80u             /* cartridge_thread */
#define CARTRIDGE_EVENTS 0x8011c590u
#define CARTRIDGE_EVENT_BUFFER 0x8011c5a8u
#define CARTRIDGE_DONE 0x22222222
#define START_TRANSFER 0x8007d970u              /* start_rom_transfer */
#define START_HANDLE_TRANSFER 0x8007da50u       /* start_device_transfer */
#define BUS_FREE 0x8011ca58u
#define BUS_FREE_BUFFER 0x8011ca50u
#define bus_queue_ready U32_AT(0x8008d1d0u)

#define VIDEO_THREAD 0x8011ca70u
#define VIDEO_STACK 0x8011cc20u
#define VIDEO_ENTRY 0x8007e298u                 /* video_thread */
#define VIDEO_EVENTS 0x8011dc20u
#define VIDEO_EVENT_BUFFER 0x8011dc38u
#define STACK_SIZE 0x1000u
enum { EVENT_COUNTER = 3, EVENT_RETRACE = 7, EVENT_CARTRIDGE = 8 };
enum { NO_WAIT = 0, WAIT = 1 };
#define THIS_THREAD 0
#define UNCHANGED (-1)

/* A message to a manager. A device event has only a kind. */
typedef struct {
    u16 kind;
    u8 priority;
    u32 reply_queue;
    u8 unknown_08[0x10];
} Request;
#define retrace_event (*(Request *)0x8011dc50u)
#define counter_event (*(Request *)0x8011dc68u)
enum { KIND_RETRACE = 13, KIND_COUNTER = 14 };

#define retraces_left U16_AT(0x8011dc80u)
/* The processor's cycle counter is 32 bits wide; this clock extends it. */
#define retrace_total U32_AT(0x8011eeccu)

/* Timers wait in a ring. This one is its fixed end. */
typedef struct Timer {
    struct Timer *next, *previous;
    u64 interval, remaining;
    u32 queue, message;
} Timer;
#define timer_ring (*(Timer **)0x8008d5d0u)

void osCreateMesgQueue_recomp(u32 queue, u32 messages, s32 count);
s32 osSendMesg_recomp(u32 queue, u32 message, s32 wait);
s32 osRecvMesg_recomp(u32 queue, void *message, s32 wait);
void osSetEventMesg_recomp(s32 event, u32 queue, u32 message);
s32 osGetThreadPri_recomp(u32 thread);
void osSetThreadPri_recomp(u32 thread, s32 priority);
void osCreateThread_recomp(u32 thread, s32 id, u32 entry, void *argument, u32 stack, s32 priority);
void osStartThread_recomp(u32 thread);
void __osViInit_recomp(void);
void reset_clock_and_timers(void);
const VideoState *shown_video_state(void);
u32 disable_interrupts(void);                        /* interrupts off */
void restore_interrupts(u32 mask);                   /* and back */
void show_next_frame(void);                       /* shows the next frame */
void handle_timer_interrupt(void);                       /* counter interrupt: runs the timers */
u32 read_cycle_counter(void);                        /* the cycle counter */
u32 translate_mapped_address(u32 address);                 /* asks the address translation table */

#define DEVICE __attribute__((noinline, section(".recomp_patch")))

DEVICE u32 physical_address_of(u32 address) {
    const s32 direct = address >= 0x80000000u && address < 0xa0000000u;
    const s32 uncached = address >= 0xa0000000u && address < 0xc0000000u;
    return direct || uncached ? address & 0x1fffffffu : translate_mapped_address(address);
}

DEVICE void create_cartridge_bus_queue(void) {
    bus_queue_ready = 1;
    osCreateMesgQueue_recomp(BUS_FREE, BUS_FREE_BUFFER, 1);
    osSendMesg_recomp(BUS_FREE, 0, NO_WAIT);
}

/* The caller takes the new thread's priority until that thread is ready.
 * Returns the priority to go back to. */
static s32 raise_priority(s32 priority) {
    const s32 own = osGetThreadPri_recomp(THIS_THREAD);
    if (own >= priority) return UNCHANGED;
    osSetThreadPri_recomp(THIS_THREAD, priority);
    return own;
}

/* Starts the cartridge thread. The queue, its buffer and its length are the
 * caller's; osPiStartDma sends requests to it. */
DEVICE void start_cartridge_thread(s32 priority, u32 queue, u32 messages, s32 count) {
    Manager *const manager = &cartridge_manager;
    if (manager->started) return;
    osCreateMesgQueue_recomp(queue, messages, count);
    osCreateMesgQueue_recomp(CARTRIDGE_EVENTS, CARTRIDGE_EVENT_BUFFER, 1);
    if (!bus_queue_ready) create_cartridge_bus_queue();
    osSetEventMesg_recomp(EVENT_CARTRIDGE, CARTRIDGE_EVENTS, CARTRIDGE_DONE);
    const s32 before = raise_priority(priority);
    const u32 mask = disable_interrupts();
    manager->started = 1;
    manager->thread = CARTRIDGE_THREAD;
    manager->commands = queue;
    manager->events = CARTRIDGE_EVENTS;
    manager->bus_free = BUS_FREE;
    manager->start_transfer = START_TRANSFER;
    manager->start_handle_transfer = START_HANDLE_TRANSFER;
    osCreateThread_recomp(CARTRIDGE_THREAD, 0, CARTRIDGE_ENTRY, manager, CARTRIDGE_STACK + STACK_SIZE, priority);
    osStartThread_recomp(CARTRIDGE_THREAD);
    restore_interrupts(mask);
    if (before != UNCHANGED) osSetThreadPri_recomp(THIS_THREAD, before);
}

/* Starts the video thread, which also keeps the clock and the timers. */
DEVICE void start_video_thread(s32 priority) {
    Manager *const manager = &video_manager;
    if (manager->started) return;
    reset_clock_and_timers();
    osCreateMesgQueue_recomp(VIDEO_EVENTS, VIDEO_EVENT_BUFFER, 5);
    retrace_event.kind = KIND_RETRACE;
    retrace_event.priority = 0;
    retrace_event.reply_queue = 0;
    counter_event.kind = KIND_COUNTER;
    counter_event.priority = 0;
    counter_event.reply_queue = 0;
    osSetEventMesg_recomp(EVENT_RETRACE, VIDEO_EVENTS, (u32)&retrace_event);
    osSetEventMesg_recomp(EVENT_COUNTER, VIDEO_EVENTS, (u32)&counter_event);
    const s32 before = raise_priority(priority);
    const u32 mask = disable_interrupts();
    manager->started = 1;
    manager->thread = VIDEO_THREAD;
    manager->commands = VIDEO_EVENTS;
    manager->events = VIDEO_EVENTS;
    manager->bus_free = 0;
    manager->start_transfer = 0;
    manager->start_handle_transfer = 0;
    osCreateThread_recomp(VIDEO_THREAD, 0, VIDEO_ENTRY, manager, VIDEO_STACK + STACK_SIZE, priority);
    __osViInit_recomp();
    osStartThread_recomp(VIDEO_THREAD);
    restore_interrupts(mask);
    if (before != UNCHANGED) osSetThreadPri_recomp(THIS_THREAD, before);
}

/* The video thread. It never returns. */
DEVICE void video_thread(const Manager *manager) {
    const VideoState *video = shown_video_state();
    retraces_left = video->retraces;
    if (retraces_left == 0) retraces_left = 1;
    for (;;) {
        const Request *event;
        osRecvMesg_recomp(manager->events, &event, WAIT);
        switch (event->kind) {
        case KIND_RETRACE:
            show_next_frame();
            if (--retraces_left == 0) {
                video = shown_video_state();
                if (video->queue) osSendMesg_recomp(video->queue, video->message, NO_WAIT);
                retraces_left = video->retraces;
            }
            ++retrace_total;
            {
                const u32 before = clock_last_count;
                clock_last_count = read_cycle_counter();
                clock_cycles += clock_last_count - before;
            }
            break;
        case KIND_COUNTER:
            handle_timer_interrupt();
            break;
        }
    }
}

DEVICE u32 shown_frame_buffer(void) {
    const u32 mask = disable_interrupts();
    const u32 framebuffer = video_shown->framebuffer;
    restore_interrupts(mask);
    return framebuffer;
}

DEVICE u32 next_frame_buffer(void) {
    const u32 mask = disable_interrupts();
    const u32 framebuffer = video_next->framebuffer;
    restore_interrupts(mask);
    return framebuffer;
}

DEVICE void set_next_frame_buffer(u32 framebuffer) {
    const u32 mask = disable_interrupts();
    video_next->framebuffer = framebuffer;
    video_next->changes |= VIDEO_FRAMEBUFFER;
    restore_interrupts(mask);
}

DEVICE void reset_clock_and_timers(void) {
    Timer *const ring = timer_ring;
    clock_cycles = 0;
    clock_last_count = 0;
    retrace_total = 0;
    ring->previous = ring;
    ring->next = ring;
    ring->remaining = 0;
    ring->interval = 0;
    ring->queue = 0;
    ring->message = 0;
}

DEVICE const VideoState *shown_video_state(void) {
    return video_shown;
}
