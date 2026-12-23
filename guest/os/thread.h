/* Records shared by the recovered thread, message and timer code. The layouts
 * are proven by guest/os/exceptions.s, which saves and loads the same thread.
 * Evidence: docs/system-library-source.md. */
#pragma once

typedef unsigned char u8;
typedef unsigned short u16;
typedef signed int s32;
typedef unsigned int u32;
typedef signed long long s64;
typedef unsigned long long u64;

typedef struct Thread Thread;

/* A list is a pointer to its first thread, highest priority first. Every list
 * ends in the record at 0x8008D1B0, which has priority -1 and no next thread. */
typedef Thread *ThreadList;

enum { THREAD_STOPPED = 1, THREAD_READY = 2, THREAD_RUNNING = 4, THREAD_WAITING = 8 };

struct Thread {
    Thread *next;               /* 000 in the list the thread is in */
    s32 priority;               /* 004 */
    ThreadList *list;           /* 008 that list, or 0 */
    Thread *next_thread;        /* 00C list of all threads */
    u16 state;                  /* 010 */
    u16 faults;                 /* 012 1 = break, 2 = another exception */
    s32 id;                     /* 014 */
    s32 uses_fpu;               /* 018 */
    u32 unknown_1C;
    u64 at_to_v1[3];            /* 020 */
    s64 a0;                     /* 038 */
    u64 a1_to_gp[22];           /* 040 */
    s64 sp;                     /* 0F0 */
    u64 fp;                     /* 0F8 */
    s64 ra;                     /* 100 */
    u64 lo, hi;                 /* 108, 110 */
    u32 status;                 /* 118 */
    u32 pc;                     /* 11C */
    u32 cause, bad_address;     /* 120, 124 */
    u32 rcp_mask;               /* 128 RCP interrupt sources, six bits */
    u32 fpu_control;            /* 12C */
    u64 fpu[16];                /* 130 */
};
_Static_assert(__builtin_offsetof(Thread, sp) == 0xf0 && sizeof(Thread) == 0x1b0, "thread layout");

typedef struct {
    ThreadList receivers;       /* 00 waiting for a message */
    ThreadList senders;         /* 04 waiting for room */
    s32 count;                  /* 08 */
    s32 first;                  /* 0C index of the oldest message */
    s32 capacity;               /* 10 */
    u32 *messages;              /* 14 */
} MessageQueue;

typedef struct {
    MessageQueue *queue;
    u32 message;
} Event;

#define NO_THREADS ((Thread *)0x8008d1b0u)      /* the end of every list */
#define ready_threads (*(ThreadList *)0x8008d1b8u)
#define all_threads (*(Thread **)0x8008d1bcu)
#define running_thread (*(Thread **)0x8008d1c0u)
#define events ((Event *)0x8011c5b0u)
#define allowed_interrupts (*(u32 *)0x8008d090u)        /* CPU lines and, from bit 16, RCP sources */

u32 func_8007E0E0(void);                                /* interrupts off; returns the old enable bit */
void func_8007E100(u32 enable);                         /* puts that bit back */
void func_8007DA5C(ThreadList *list, Thread *thread);   /* adds a thread by priority */
Thread *func_8007DAA4(ThreadList *list);                /* takes the first thread */
void func_8007D95C(ThreadList *list);                   /* waits in the list; returns when run again */
void func_8007DAB4(void);                               /* runs the first ready thread; does not return */
void func_8007E260(ThreadList *list, Thread *thread);   /* removes a thread */
void osStartThread(Thread *thread);
s32 osSendMesg(MessageQueue *queue, u32 message, s32 wait);
