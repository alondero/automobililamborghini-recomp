#include "thread.h"

/* Timers that send a message, once or repeatedly.
 *   osSetTimer     runtime 0x80082420  starts a timer
 *   func_8008619C  runtime 0x8008559C  handles a timer interrupt
 *   func_80086314  runtime 0x80085714  sets the next timer interrupt
 *   func_80086388  runtime 0x80085788  puts a timer in the list
 * Times are in units of the processor's counter, 46.875 MHz.
 * Evidence: docs/system-library-source.md. The host runs its own timers, so the
 * game does not use this copy. */

typedef struct Timer Timer;
struct Timer {
    Timer *next, *previous;     /* 00 ring, soonest first */
    u64 interval;               /* 08 0 = once */
    u64 wait;                   /* 10 after the timer before this one */
    MessageQueue *queue;        /* 18 or 0 */
    u32 message;                /* 1C */
};
_Static_assert(sizeof(Timer) == 0x20, "timer layout");

/* The ring's own record. Its wait and message fields mean nothing. */
#define timers (*(Timer **)0x8008d5d0u)
#define last_count (*(u32 *)0x8011eed0u)        /* counter when the first timer's wait began */

enum { NO_WAIT = 0 };

u32 func_80086520(void);                        /* reads the counter */
void func_80087680(u32 count);                  /* interrupt when the counter gets there */
void func_80086314(u64 wait);
u64 func_80086388(Timer *timer);

s32 osSetTimer(Timer *timer, u64 delay, u64 interval, MessageQueue *queue, u32 message) {
    timer->next = 0;
    timer->previous = 0;
    timer->interval = interval;
    timer->wait = delay != 0 ? delay : interval;
    timer->queue = queue;
    timer->message = message;
    /* The time the first timer has already waited is not taken into account: a new
     * first timer makes the others late by it, and any other new timer comes early. */
    u64 wait = func_80086388(timer);
    if (timers->next == timer) func_80086314(wait);
    return 0;
}

void func_8008619C(void) {
    if (timers->next == timers) return;
    for (;;) {
        Timer *timer = timers->next;
        if (timer == timers) {          /* the last one ended */
            func_80087680(0);
            last_count = 0;
            return;
        }
        u32 now = func_80086520();
        u32 passed = now - last_count;
        last_count = now;
        if (passed < timer->wait) {
            timer->wait -= passed;
            func_80086314(timer->wait);
            return;
        }
        timer->previous->next = timer->next;
        timer->next->previous = timer->previous;
        timer->next = 0;
        timer->previous = 0;
        if (timer->queue != 0) osSendMesg(timer->queue, timer->message, NO_WAIT);
        if (timer->interval != 0) {
            timer->wait = timer->interval;
            func_80086388(timer);
        }
    }
}

/* A wait longer than the 32-bit counter can hold ends early. The handler then
 * finds time left and calls this again. */
void func_80086314(u64 wait) {
    u32 enable = func_8007E0E0();
    last_count = func_80086520();
    func_80087680((u32)(last_count + wait));
    func_8007E100(enable);
}

/* Returns the wait after the timer before it. */
u64 func_80086388(Timer *timer) {
    u32 enable = func_8007E0E0();
    Timer *after = timers->next;
    u64 wait = timer->wait;
    while (after != timers && wait > after->wait) {
        wait -= after->wait;
        after = after->next;
    }
    timer->wait = wait;
    if (after != timers) after->wait -= wait;
    timer->next = after;
    timer->previous = after->previous;
    after->previous->next = timer;
    after->previous = timer;
    func_8007E100(enable);
    return wait;
}
