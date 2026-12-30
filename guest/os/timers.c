#include "thread.h"

/* Timers that send a message, once or repeatedly.
 *   osSetTimer     runtime 0x80082420  starts a timer
 *   handle_timer_interrupt  runtime 0x8008559C  handles a timer interrupt
 *   set_timer_wait  runtime 0x80085714  sets the next timer interrupt
 *   insert_timer  runtime 0x80085788  puts a timer in the list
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

u32 read_cycle_counter(void);                        /* reads the counter */
void set_timer_compare(u32 count);                  /* interrupt when the counter gets there */
void set_timer_wait(u64 wait);
u64 insert_timer(Timer *timer);

s32 osSetTimer(Timer *timer, u64 delay, u64 interval, MessageQueue *queue, u32 message) {
    timer->next = 0;
    timer->previous = 0;
    timer->interval = interval;
    timer->wait = delay != 0 ? delay : interval;
    timer->queue = queue;
    timer->message = message;
    /* The time the first timer has already waited is not taken into account: a new
     * first timer makes the others late by it, and any other new timer comes early. */
    u64 wait = insert_timer(timer);
    if (timers->next == timer) set_timer_wait(wait);
    return 0;
}

void handle_timer_interrupt(void) {
    if (timers->next == timers) return;
    for (;;) {
        Timer *timer = timers->next;
        if (timer == timers) {          /* the last one ended */
            set_timer_compare(0);
            last_count = 0;
            return;
        }
        u32 now = read_cycle_counter();
        u32 passed = now - last_count;
        last_count = now;
        if (passed < timer->wait) {
            timer->wait -= passed;
            set_timer_wait(timer->wait);
            return;
        }
        timer->previous->next = timer->next;
        timer->next->previous = timer->previous;
        timer->next = 0;
        timer->previous = 0;
        if (timer->queue != 0) osSendMesg(timer->queue, timer->message, NO_WAIT);
        if (timer->interval != 0) {
            timer->wait = timer->interval;
            insert_timer(timer);
        }
    }
}

/* A wait longer than the 32-bit counter can hold ends early. The handler then
 * finds time left and calls this again. */
void set_timer_wait(u64 wait) {
    u32 enable = disable_interrupts();
    last_count = read_cycle_counter();
    set_timer_compare((u32)(last_count + wait));
    restore_interrupts(enable);
}

/* Returns the wait after the timer before it. */
u64 insert_timer(Timer *timer) {
    u32 enable = disable_interrupts();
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
    restore_interrupts(enable);
    return wait;
}
