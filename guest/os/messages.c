#include "thread.h"

/* Message queues.
 *   osCreateMesgQueue  runtime 0x80073750  prepares an empty queue
 *   osSetEventMesg     runtime 0x800740C0  links an interrupt to a queue
 *   osRecvMesg         runtime 0x80074450  takes the oldest message
 *   osSendMesg         runtime 0x80074EE0  adds a message
 * Interrupts post their events in guest/os/exceptions.s.
 * Evidence: docs/system-library-source.md. The host runs its own queues, so the
 * game does not use this copy. */

enum { WAIT = 1 };
enum { DONE = 0, NOT_READY = -1 };

void osCreateMesgQueue(MessageQueue *queue, u32 *messages, s32 capacity) {
    queue->receivers = NO_THREADS;
    queue->senders = NO_THREADS;
    queue->count = 0;
    queue->first = 0;
    queue->capacity = capacity;
    queue->messages = messages;
}

void osSetEventMesg(s32 event, MessageQueue *queue, u32 message) {
    u32 enable = disable_interrupts();
    events[event].queue = queue;
    events[event].message = message;
    restore_interrupts(enable);
}

/* With `target` 0 the message is dropped. Any `wait` but 0 waits. */
s32 osRecvMesg(MessageQueue *queue, u32 *target, s32 wait) {
    u32 enable = disable_interrupts();
    /* Another thread can take the message before this one runs again. */
    while (queue->count == 0) {
        if (wait == 0) {
            restore_interrupts(enable);
            return NOT_READY;
        }
        running_thread->state = THREAD_WAITING;
        give_up_processor(&queue->receivers);
    }
    if (target != 0) *target = queue->messages[queue->first];
    queue->first = (queue->first + 1) % queue->capacity;
    --queue->count;
    if (queue->senders->next != 0) osStartThread(take_first_thread(&queue->senders));
    restore_interrupts(enable);
    return DONE;
}

/* Unlike a receive, only a `wait` of 1 waits. */
s32 osSendMesg(MessageQueue *queue, u32 message, s32 wait) {
    u32 enable = disable_interrupts();
    while (queue->count >= queue->capacity) {
        if (wait != WAIT) {
            restore_interrupts(enable);
            return NOT_READY;
        }
        running_thread->state = THREAD_WAITING;
        give_up_processor(&queue->senders);
    }
    queue->messages[(queue->first + queue->count) % queue->capacity] = message;
    ++queue->count;
    if (queue->receivers->next != 0) osStartThread(take_first_thread(&queue->receivers));
    restore_interrupts(enable);
    return DONE;
}
