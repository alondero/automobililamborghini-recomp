#include "thread.h"

/* Threads: creation, start, priority and end.
 *   osCreateThread  runtime 0x80073240  prepares a stopped thread
 *   osStartThread   runtime 0x80073390  makes a thread ready to run
 *   osSetThreadPri  runtime 0x80073670  changes a priority
 *   func_8007E260   runtime 0x8007D660  removes a thread from a list
 *   osGetThreadPri  runtime 0x8007D950  reads a priority
 *   func_80085B10   runtime 0x80084F10  destroys a thread
 * The switch itself is guest/os/exceptions.s.
 * Evidence: docs/system-library-source.md. The host runs its own threads, so the
 * game does not use this copy. */

#define THREAD_RETURNED 0x8007d030u             /* exceptions.s: destroys the running thread */
#define ALL_INTERRUPTS 0x003fff01u
#define STATUS_CPU_LINES_IE 0x0000ff01u
#define STATUS_EXCEPTION 0x00000002u            /* cleared by the first switch to the thread */
#define FPU_FLUSH_AND_INVALID 0x01000800u       /* tiny results become 0; an invalid operation is a fault */
#define FIRST_FRAME 16                          /* argument space the thread's function may write to */

/* Lets the running thread go on only while no ready thread has a higher priority. */
static inline void give_way(void) {
    if (running_thread->priority < ready_threads->priority) {
        running_thread->state = THREAD_READY;
        func_8007D95C(&ready_threads);
    }
}

void osCreateThread(Thread *thread, s32 id, u32 entry, s32 argument, s32 stack_end, s32 priority) {
    thread->id = id;
    thread->priority = priority;
    thread->next = 0;
    thread->list = 0;
    thread->pc = entry;
    thread->a0 = argument;
    thread->sp = (s64)stack_end - FIRST_FRAME;
    thread->ra = (s32)THREAD_RETURNED;
    thread->status = (ALL_INTERRUPTS & STATUS_CPU_LINES_IE) | STATUS_EXCEPTION;
    thread->rcp_mask = ALL_INTERRUPTS >> 16;
    thread->fpu_control = FPU_FLUSH_AND_INVALID;
    thread->uses_fpu = 0;
    thread->state = THREAD_STOPPED;
    thread->faults = 0;

    u32 enable = func_8007E0E0();
    thread->next_thread = all_threads;
    all_threads = thread;
    func_8007E100(enable);
}

void osStartThread(Thread *thread) {
    u32 enable = func_8007E0E0();
    switch (thread->state) {
    case THREAD_WAITING:
        thread->state = THREAD_READY;
        func_8007DA5C(&ready_threads, thread);
        break;
    case THREAD_STOPPED:
        if (thread->list == 0 || thread->list == &ready_threads) {
            thread->state = THREAD_READY;
            func_8007DA5C(&ready_threads, thread);
        } else {
            /* It was stopped while it waited. It waits again, and the first
             * thread of that list goes on instead. */
            thread->state = THREAD_WAITING;
            func_8007DA5C(thread->list, thread);
            func_8007DA5C(&ready_threads, func_8007DAA4(thread->list));
        }
        break;
    }
    /* Start-up has no running thread to save. */
    if (running_thread == 0) func_8007DAB4();
    else give_way();
    func_8007E100(enable);
}

/* No thread means the running one. */
void osSetThreadPri(Thread *thread, s32 priority) {
    u32 enable = func_8007E0E0();
    if (thread == 0) thread = running_thread;
    if (thread->priority != priority) {
        thread->priority = priority;
        if (thread != running_thread && thread->state != THREAD_STOPPED) {
            func_8007E260(thread->list, thread);
            func_8007DA5C(thread->list, thread);
        }
        give_way();
    }
    func_8007E100(enable);
}

s32 osGetThreadPri(Thread *thread) {
    if (thread == 0) thread = running_thread;
    return thread->priority;
}

/* A list and a thread both start with the pointer to the next thread, so the
 * link to change can be in either. */
void func_8007E260(ThreadList *list, Thread *thread) {
    ThreadList *link = list;
    for (Thread *next = *link; next != 0; link = &next->next, next = *link) {
        if (next == thread) {
            *link = thread->next;
            return;
        }
    }
}

/* No thread means the running one, and then the call does not return. */
void func_80085B10(Thread *thread) {
    u32 enable = func_8007E0E0();
    if (thread == 0) thread = running_thread;
    else if (thread->state != THREAD_STOPPED) func_8007E260(thread->list, thread);

    if (all_threads == thread) {
        all_threads = all_threads->next_thread;
    } else {
        Thread *before = all_threads;
        for (Thread *next = before->next_thread; next != 0; before = next, next = before->next_thread) {
            if (next == thread) {
                before->next_thread = thread->next_thread;
                break;
            }
        }
    }
    if (thread == running_thread) func_8007DAB4();
    func_8007E100(enable);
}
