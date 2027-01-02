#include "game_flow.h"
#include "message_queues.h"
#include "native_ticks.h"

/* Recovered USA task scheduler, runtime 0x80073780..0x800740BC. One thread
 * shares the RSP and the RDP between the game's graphics tasks and the audio
 * tasks, and passes each retrace to the threads that asked for it. An audio
 * task goes first: at a retrace it makes a running graphics task yield.
 * Evidence and contracts: docs/device-code-source.md. */

/* The two processors a task may need. A set bit means "still to do" in a task's
 * state, and "free" in the mask of the function that picks the next tasks. */
enum { RDP = 1, RSP = 2 };
#define PROCESSORS (RSP | RDP)
enum { STATE_YIELD_ASKED = 0x10, STATE_YIELDED = 0x20 };
enum {
    TASK_PROCESSORS = 7,
    TASK_KEEPS_RSP = 0x10,          /* goes ahead of a waiting audio task */
    TASK_LAST_OF_FRAME = 0x20,
    TASK_SHOWS_FRAME = 0x40,
};
enum { TYPE_GRAPHICS = 1, TYPE_AUDIO = 2 };

/* What a client sends to the scheduler; see guest/task_submit.c. The RSP's own
 * task header starts at `type`. */
typedef struct Task {
    struct Task *next;
    u32 state;
    u32 flags;
    u32 framebuffer;
    u32 type;
    u8 unknown_14[0x24];
    u32 output;
    u64 *output_size;               /* written by the RSP program */
    u8 unknown_40[0x10];
    u32 reply_queue, reply;
} Task;
_Static_assert(__builtin_offsetof(Task, output) == 0x38, "output");
_Static_assert(__builtin_offsetof(Task, reply) == 0x54, "reply");

typedef struct Client {
    struct Client *next;
    u32 queue;
} Client;

typedef struct {
    s16 retrace_message;            /* clients receive the address of a message */
    u8 unknown_002[0x1e];
    s16 reset_message;
    u8 unknown_022[0x1e];
    u8 events[0x18];                /* message queues, 0x18 bytes each */
    u32 event_messages[8];
    u8 tasks[0x18];
    u32 task_messages[8];
    u8 thread[0x1b0];
    Client *clients;
    Task *audio_first, *graphics_first;
    Task *audio_last, *graphics_last;
    Task *rsp_task, *rdp_task;      /* running now */
    u32 retraces;
    s32 audio_waiting;
} Scheduler;
_Static_assert(__builtin_offsetof(Scheduler, events) == 0x40, "events");
_Static_assert(__builtin_offsetof(Scheduler, tasks) == 0x78, "tasks");
_Static_assert(__builtin_offsetof(Scheduler, thread) == 0xb0, "thread");
_Static_assert(__builtin_offsetof(Scheduler, clients) == 0x260, "clients");
_Static_assert(__builtin_offsetof(Scheduler, audio_waiting) == 0x280, "audio_waiting");

enum { ON_RETRACE = 666, ON_RSP_DONE, ON_RDP_DONE, ON_RESET };  /* to this thread */
enum { EVENT_RSP = 4, EVENT_RDP = 9, EVENT_RESET = 14 };
enum { NO_WAIT = 0, WAIT = 1 };
#define EMPTY (-1)
#define INTERRUPTS_OFF 1
#define VIDEO_THREAD_PRIORITY 254
#define SCHEDULER_THREAD_ID 4
#define SCHEDULER_ENTRY 0x80073c84u             /* scheduler_thread in the ROM */

/* Set when the scheduler hands a list to the RDP. No reader was found. */
#define rdp_started U32_AT(0x8008d0d0u)
#define unused_8008d0d4 U32_AT(0x8008d0d4u)
/* 1 in the ROM: the screen stays black until the first frame is complete. */
#define screen_held_black U32_AT(0x8008d0d8u)

s32 osRecvMesg_recomp(void *queue, void *message, s32 wait);
s32 osSendMesg_recomp(u32 queue, u32 message, s32 wait);
void osCreateMesgQueue_recomp(void *queue, void *messages, s32 count);
void osSetEventMesg_recomp(s32 event, void *queue, s32 message);
void osCreateThread_recomp(void *thread, s32 id, u32 entry, void *argument, u32 stack, s32 priority);
void osStartThread_recomp(void *thread);
u32 osSetIntMask_recomp(u32 mask);
void osViSetEvent_recomp(void *queue, s32 message, u32 retraces);
void osSpTaskLoad_recomp(u32 *rsp_header);
void osSpTaskStartGo_recomp(u32 *rsp_header);
void osSpTaskYield_recomp(void);
u32 osSpTaskYielded_recomp(u32 *rsp_header);
void blank_picture(s32 black);
void set_video_mode(u32 video_mode);
void start_video_thread(s32 priority);               /* starts the video thread */
u32 shown_frame_buffer(void);                        /* the frame on the screen */
u32 next_frame_buffer(void);                        /* the frame for the next retrace */
void set_next_frame_buffer(u32 framebuffer);
void empty_data_cache(void);                       /* writes back the whole data cache */
s32 start_rdp_list(u32 list, u64 size);          /* starts the RDP */

#define SCHEDULER __attribute__((noinline, section(".recomp_patch")))

/* Three of the original functions take their arguments in s0, s1, s3 and s4.
 * These entries keep that contract; the code here calls the C bodies. */
#define TAKE_REGISTER(variable, name) register variable __asm__(name)

/* A graphics task may start only when no finished frame waits for its retrace,
 * because the task may draw into the buffer that is still on the screen. That makes two
 * retraces for each picture. The port's renderer keeps the shown picture itself, so the
 * pictures of the ticks need not wait. */
SCHEDULER Task *graphics_task_may_start(Task *task) {
    if (!task) return 0;
#ifndef LAMBO_GUEST_VANILLA
    if (tick_pictures > 0) return task;
#endif
    const u32 shown = shown_frame_buffer();
    return shown == next_frame_buffer() ? task : 0;
}

static void start_tasks(Scheduler *scheduler, Task *rsp, Task *rdp) {
    if (rsp) {
        if (rsp->type == TYPE_AUDIO) empty_data_cache();
        rsp->state &= ~(u32)(STATE_YIELD_ASKED | STATE_YIELDED);
        osSpTaskLoad_recomp(&rsp->type);
        osSpTaskStartGo_recomp(&rsp->type);
        scheduler->rsp_task = rsp;
        if (rsp == rdp) scheduler->rdp_task = rdp;
    }
    /* The RSP feeds the RDP itself when one task has both. */
    if (rdp && rdp != rsp) {
        start_rdp_list(rdp->output, *rdp->output_size);
        rdp_started = 1;
        unused_8008d0d4 = 0;
        scheduler->rdp_task = rdp;
    }
}

SCHEDULER void start_picked_tasks_entry(void) {
    TAKE_REGISTER(Task *rsp, "s0");
    TAKE_REGISTER(Task *rdp, "s1");
    TAKE_REGISTER(Scheduler *scheduler, "s3");
    __asm__ volatile("" : "=r"(rsp), "=r"(rdp), "=r"(scheduler));
    start_tasks(scheduler, rsp, rdp);
}

static void drop_first_graphics(Scheduler *scheduler) {
    scheduler->graphics_first = scheduler->graphics_first->next;
    if (!scheduler->graphics_first) scheduler->graphics_last = 0;
}

/* Picks tasks for the free processors and returns the processors left over. */
SCHEDULER u32 pick_next_tasks(Scheduler *scheduler, Task **rsp, Task **rdp, u32 free) {
    for (;;) {
        Task *const graphics = scheduler->graphics_first;
        Task *const audio = scheduler->audio_first;
        u32 left = free;
        if (scheduler->audio_waiting && (free & RSP)) {
            left &= ~(u32)RSP;
            if (graphics && (graphics->flags & TASK_KEEPS_RSP)) {
                *rsp = graphics;        /* stays in the list */
            } else {
                *rsp = audio;
                scheduler->audio_waiting = 0;
                scheduler->audio_first = scheduler->audio_first->next;
                if (!scheduler->audio_first) scheduler->audio_last = 0;
            }
        } else if (graphics_task_may_start(graphics)) {
            switch (graphics->flags & TASK_PROCESSORS) {
            case RSP | RDP:
                if (graphics->state & STATE_YIELDED) {
                    /* It may have finished with the RDP before it yielded. */
                    if (!(free & RSP)) break;
                    *rsp = graphics;
                    left &= ~(u32)RSP;
                    if (graphics->state & RDP) {
                        *rdp = graphics;
                        left &= ~(u32)RDP;
                    }
                    drop_first_graphics(scheduler);
                } else if (free == PROCESSORS) {
                    *rdp = graphics;
                    *rsp = graphics;
                    left &= ~(u32)PROCESSORS;
                    drop_first_graphics(scheduler);
                }
                break;
            case RSP:
            case 6:
            case 7:
                /* One processor after the other; it leaves the list with the RDP. */
                if (graphics->state & RSP) {
                    if (free & RSP) {
                        *rsp = graphics;
                        left &= ~(u32)RSP;
                    }
                } else if ((graphics->state & RDP) && (free & RDP)) {
                    *rdp = graphics;
                    left &= ~(u32)RDP;
                    drop_first_graphics(scheduler);
                }
                break;
            }
        }
        if (left == free) return left;
        free = left;
    }
}

/* Answers the client once both processors are done; returns 1 if so. */
static s32 finish_task(Task *task) {
    if (task->state & PROCESSORS) return 0;
    osSendMesg_recomp(task->reply_queue, task->reply, WAIT);
    if (task->type == TYPE_GRAPHICS && (task->flags & TASK_SHOWS_FRAME) && (task->flags & TASK_LAST_OF_FRAME)) {
        if (screen_held_black) {
            blank_picture(0);
            screen_held_black = 0;
        }
        set_next_frame_buffer(task->framebuffer);
    }
    return 1;
}

SCHEDULER s32 finish_task_entry(void) {
    TAKE_REGISTER(Task *task, "s0");
    __asm__ volatile("" : "=r"(task));
    return finish_task(task);
}

static void start_next_tasks(Scheduler *scheduler) {
    Task *rsp = 0, *rdp = 0;
    const u32 free = (scheduler->rsp_task ? 0u : RSP) | (scheduler->rdp_task ? 0u : RDP);
    if (pick_next_tasks(scheduler, &rsp, &rdp, free) != free) start_tasks(scheduler, rsp, rdp);
}

static void tell_clients(const Scheduler *scheduler, const s16 *message) {
    const Client *client;
    for (client = scheduler->clients; client; client = client->next)
        osSendMesg_recomp(client->queue, (u32)message, NO_WAIT);
}

static void on_retrace(Scheduler *scheduler) {
    Task *task;
    ++scheduler->retraces;
    while (osRecvMesg_recomp(scheduler->tasks, &task, NO_WAIT) != EMPTY) {
        if (task->type == TYPE_AUDIO) {
            if (scheduler->audio_last) scheduler->audio_last->next = task;
            else scheduler->audio_first = task;
            scheduler->audio_last = task;
            scheduler->audio_waiting = 1;
        } else {
            if (scheduler->graphics_last) scheduler->graphics_last->next = task;
            else scheduler->graphics_first = task;
            scheduler->graphics_last = task;
        }
        task->next = 0;
        task->state = task->flags & PROCESSORS;
    }
    Task *const running = scheduler->rsp_task;
    if (scheduler->audio_waiting && running) {
        /* The RSP interrupt that follows the yield starts the audio task. */
        if (running->type == TYPE_GRAPHICS) {
            running->state |= STATE_YIELD_ASKED;
            osSpTaskYield_recomp();
        }
    } else {
        start_next_tasks(scheduler);
    }
    tell_clients(scheduler, &scheduler->retrace_message);
}

SCHEDULER void scheduler_retrace_entry(void) {
    TAKE_REGISTER(Scheduler *scheduler, "s4");
    __asm__ volatile("" : "=r"(scheduler));
    on_retrace(scheduler);
}

/* A finished task can report just after a save state replaced guest RAM, when no
 * task is recorded. The original then uses address 0; the port ignores the event. */
static void on_rsp_done(Scheduler *scheduler) {
    Task *const task = scheduler->rsp_task;
    if (!task) return;
    scheduler->rsp_task = 0;
    if ((task->state & STATE_YIELD_ASKED) && osSpTaskYielded_recomp(&task->type)) {
        task->state |= STATE_YIELDED;
        /* Other kinds never left the list. */
        if ((task->flags & TASK_PROCESSORS) == (RSP | RDP)) {
            task->next = scheduler->graphics_first;
            scheduler->graphics_first = task;
            if (!scheduler->graphics_last) scheduler->graphics_last = task;
        }
    } else {
        task->state &= ~(u32)RSP;
        finish_task(task);
    }
    start_next_tasks(scheduler);
}

static void on_rdp_done(Scheduler *scheduler) {
    Task *const task = scheduler->rdp_task;
    if (!task) return;
    scheduler->rdp_task = 0;
    task->state &= ~(u32)RDP;
    finish_task(task);
    start_next_tasks(scheduler);
}

static __attribute__((noinline)) void handle_event(Scheduler *scheduler, s32 event) {
    switch (event) {
    case ON_RETRACE: on_retrace(scheduler); break;
    case ON_RSP_DONE: on_rsp_done(scheduler); break;
    case ON_RDP_DONE: on_rdp_done(scheduler); break;
    case ON_RESET: tell_clients(scheduler, &scheduler->reset_message); break;
    }
}

/* The scheduler thread. It never returns. A save state from another build can
 * replace this thread's stack during the wait. So this function keeps nothing
 * there but the event, which the wait writes, and the work is in a function of
 * its own. */
SCHEDULER void scheduler_thread(Scheduler *scheduler) {
    for (;;) {
        s32 event;
        osRecvMesg_recomp(scheduler->events, &event, WAIT);
        handle_event(scheduler, event);
    }
}

/* The queue that clients send their tasks to. */
SCHEDULER u32 scheduler_task_queue(Scheduler *scheduler) {
    return (u32)scheduler->tasks;
}

/* Removes a client. The original reads the head of the list before it turns
 * interrupts off. */
SCHEDULER void remove_scheduler_client(Scheduler *scheduler, Client *client) {
    Client *at = scheduler->clients, *previous = 0;
    const u32 mask = osSetIntMask_recomp(INTERRUPTS_OFF);
    for (; at; previous = at, at = at->next) {
        if (at != client) continue;
        if (previous) previous->next = client->next;
        else scheduler->clients = client->next;
        break;
    }
    osSetIntMask_recomp(mask);
}

SCHEDULER void add_scheduler_client(Scheduler *scheduler, Client *client, u32 queue) {
    const u32 mask = osSetIntMask_recomp(INTERRUPTS_OFF);
    client->queue = queue;
    client->next = scheduler->clients;
    scheduler->clients = client;
    osSetIntMask_recomp(mask);
}

SCHEDULER void start_scheduler(Scheduler *scheduler, u32 stack, s32 priority, s32 video_mode, s32 retraces) {
    scheduler->rsp_task = 0;
    scheduler->rdp_task = 0;
    scheduler->clients = 0;
    scheduler->retraces = 0;
    scheduler->audio_first = 0;
    scheduler->graphics_first = 0;
    scheduler->audio_last = 0;
    scheduler->graphics_last = 0;
    scheduler->retrace_message = MESSAGE_RETRACE;
    scheduler->reset_message = MESSAGE_RESET;
    osCreateMesgQueue_recomp(scheduler->events, scheduler->event_messages, 8);
    osCreateMesgQueue_recomp(scheduler->tasks, scheduler->task_messages, 8);
    start_video_thread(VIDEO_THREAD_PRIORITY);
    set_video_mode(video_mode((u8)video_mode));
    blank_picture(1);
    osSetEventMesg_recomp(EVENT_RSP, scheduler->events, ON_RSP_DONE);
    osSetEventMesg_recomp(EVENT_RDP, scheduler->events, ON_RDP_DONE);
    osSetEventMesg_recomp(EVENT_RESET, scheduler->events, ON_RESET);
    osViSetEvent_recomp(scheduler->events, ON_RETRACE, (u8)retraces);
    osCreateThread_recomp(scheduler->thread, SCHEDULER_THREAD_ID, SCHEDULER_ENTRY, scheduler, stack, priority);
    osStartThread_recomp(scheduler->thread);
}
