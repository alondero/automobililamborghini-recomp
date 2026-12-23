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
    u32 enable = func_8007E0E0();
    events[event].queue = queue;
    events[event].message = message;
    func_8007E100(enable);
}

/* With `target` 0 the message is dropped. Any `wait` but 0 waits. */
s32 osRecvMesg(MessageQueue *queue, u32 *target, s32 wait) {
    u32 enable = func_8007E0E0();
    /* Another thread can take the message before this one runs again. */
    while (queue->count == 0) {
        if (wait == 0) {
            func_8007E100(enable);
            return NOT_READY;
        }
        running_thread->state = THREAD_WAITING;
        func_8007D95C(&queue->receivers);
    }
    if (target != 0) *target = queue->messages[queue->first];
    queue->first = (queue->first + 1) % queue->capacity;
    --queue->count;
    if (queue->senders->next != 0) osStartThread(func_8007DAA4(&queue->senders));
    func_8007E100(enable);
    return DONE;
}

/* Unlike a receive, only a `wait` of 1 waits. */
s32 osSendMesg(MessageQueue *queue, u32 message, s32 wait) {
    u32 enable = func_8007E0E0();
    while (queue->count >= queue->capacity) {
        if (wait != WAIT) {
            func_8007E100(enable);
            return NOT_READY;
        }
        running_thread->state = THREAD_WAITING;
        func_8007D95C(&queue->senders);
    }
    queue->messages[(queue->first + queue->count) % queue->capacity] = message;
    ++queue->count;
    if (queue->receivers->next != 0) osStartThread(func_8007DAA4(&queue->receivers));
    func_8007E100(enable);
    return DONE;
}
