#include "race_world.h"

/* Recovered USA audio library, common part: runtime 0x80075C70..0x80075D04,
 * 0x800783E8..0x80078434, 0x80078868..0x800788E8, 0x80078C90..0x80078CE4 and
 * 0x8007F0B0..0x8007F3F0. A memory pool, linked lists, the timed event queue
 * of a player, and readers for unaligned numbers. The effect player, the song
 * player and the mixer stand on these. Evidence: docs/audio-code-source.md. */

u32 osSetIntMask_recomp(u32 mask);
void copy_bytes(const void *source, void *target, s32 size);     /* copies bytes */

#define INTERRUPTS_OFF 1u
#define ALIGNMENT 16u

typedef struct {
    u32 start, next;
    s32 size;
    s32 unknown_0c;             /* only ever cleared */
} Pool;

typedef struct Link {
    struct Link *next, *previous;
} Link;

#define EVENT_SIZE 16
#define NO_EVENT (-1)
#define AFTER_ALL 0x7fffffff

/* A waiting event. `delay` counts from the event before it, in microseconds. */
typedef struct {
    Link link;
    s32 delay;
    s16 event[EVENT_SIZE / 2];  /* event[0] is the type */
} QueuedEvent;
_Static_assert(sizeof(QueuedEvent) == 28, "QueuedEvent stride");

/* The two heads are links themselves; only their `next` leads anywhere. */
typedef struct {
    Link free;
    Link waiting;
    s32 unknown_10;             /* only ever cleared */
} EventQueue;

/* A song file being read. */
typedef struct {
    u8 unknown_00[8];
    u8 *cursor;
} Reader;

/* The size is not reduced by the bytes the alignment skips, so the pool can
 * give out up to 15 bytes after the end of its memory. */
__attribute__((noinline, section(".recomp_patch")))
void set_up_memory_pool(Pool *pool, u32 memory, s32 size) {
    pool->start = (memory + ALIGNMENT - 1) & ~(ALIGNMENT - 1);
    pool->next = pool->start;
    pool->size = size;
    pool->unknown_0c = 0;
}

/* Memory for `count` items, or 0. Some callers name their source file and line,
 * which are not used. */
__attribute__((noinline, section(".recomp_patch")))
u32 pool_allocate(u32 file, s32 line, Pool *pool, s32 count, s32 item_size) {
    const u32 memory = pool->next;
    const u32 end = memory + (((u32)(count * item_size) + ALIGNMENT - 1) & ~(ALIGNMENT - 1));
    (void)file;
    (void)line;
    if (pool->start + (u32)pool->size < end) return 0;
    pool->next = end;
    return memory;
}

__attribute__((noinline, section(".recomp_patch")))
void unlink_list_item(Link *item) {
    if (item->next != 0) item->next->previous = item->previous;
    if (item->previous != 0) item->previous->next = item->next;
}

__attribute__((noinline, section(".recomp_patch")))
void link_list_item_after(Link *item, Link *after) {
    item->next = after->next;
    item->previous = after;
    if (after->next != 0) after->next->previous = item;
    after->next = item;
}

/* The event after a removed one inherits its delay and keeps its time. */
static void remove_event(EventQueue *queue, QueuedEvent *item) {
    QueuedEvent *const later = (QueuedEvent *)item->link.next;
    if (later != 0) later->delay += item->delay;
    unlink_list_item(&item->link);
    link_list_item_after(&item->link, &queue->free);
}

/* Drops the waiting events of one type. */
__attribute__((noinline, section(".recomp_patch")))
void drop_events_of_type(EventQueue *queue, s32 type) {
    const u32 mask = osSetIntMask_recomp(INTERRUPTS_OFF);
    QueuedEvent *item = (QueuedEvent *)queue->waiting.next, *later;
    for (; item != 0; item = later) {
        later = (QueuedEvent *)item->link.next;
        if (item->event[0] == (s16)type) remove_event(queue, item);
    }
    osSetIntMask_recomp(mask);
}

/* Drops every waiting event. */
__attribute__((noinline, section(".recomp_patch")))
void drop_all_events(EventQueue *queue) {
    const u32 mask = osSetIntMask_recomp(INTERRUPTS_OFF);
    Link *item = queue->waiting.next, *later;
    for (; item != 0; item = later) {
        later = item->next;
        unlink_list_item(item);
        link_list_item_after(item, &queue->free);
    }
    osSetIntMask_recomp(mask);
}

/* Adds an event `delay` microseconds from now, after those of the same time.
 * Without a free entry the event is lost. AFTER_ALL puts it at the end, where
 * it follows the last event at once. */
__attribute__((noinline, section(".recomp_patch")))
void post_event(EventQueue *queue, const s16 *event, s32 delay) {
    const u32 mask = osSetIntMask_recomp(INTERRUPTS_OFF);
    const s32 after_all = delay == AFTER_ALL;
    QueuedEvent *const item = (QueuedEvent *)queue->free.next;
    Link *before = &queue->waiting;
    if (item == 0) {
        osSetIntMask_recomp(mask);
        return;
    }
    unlink_list_item(&item->link);
    copy_bytes(event, item->event, EVENT_SIZE);
    for (;;) {
        QueuedEvent *const later = (QueuedEvent *)before->next;
        if (later == 0) {
            item->delay = after_all ? 0 : delay;
            break;
        }
        if (delay < later->delay) {
            item->delay = delay;
            later->delay -= delay;
            break;
        }
        delay -= later->delay;
        before = &later->link;
    }
    link_list_item_after(&item->link, before);
    osSetIntMask_recomp(mask);
}

/* Takes the next event and returns the time until it is due. */
__attribute__((noinline, section(".recomp_patch")))
s32 take_next_event(EventQueue *queue, s16 *event) {
    const u32 mask = osSetIntMask_recomp(INTERRUPTS_OFF);
    QueuedEvent *const item = (QueuedEvent *)queue->waiting.next;
    s32 delay = 0;
    if (item != 0) {
        unlink_list_item(&item->link);
        copy_bytes(item->event, event, EVENT_SIZE);
        link_list_item_after(&item->link, &queue->free);
        delay = item->delay;
    } else {
        event[0] = NO_EVENT;
    }
    osSetIntMask_recomp(mask);
    return delay;
}

__attribute__((noinline, section(".recomp_patch")))
void set_up_event_queue(EventQueue *queue, QueuedEvent *items, s32 count) {
    s32 i;
    queue->unknown_10 = 0;
    queue->waiting.next = 0;
    queue->waiting.previous = 0;
    queue->free.next = 0;
    queue->free.previous = 0;
    for (i = 0; i < count; ++i) link_list_item_after(&items[i].link, &queue->free);
}

/* A MIDI number of any length: seven bits a byte, the top bit says more follow. */
__attribute__((noinline, section(".recomp_patch")))
u32 read_midi_number(Reader *reader) {
    u32 byte = *reader->cursor++;
    u32 value = byte & 0x7f;
    while ((byte & 0x80) != 0) {
        byte = *reader->cursor++;
        value = (value << 7) + (byte & 0x7f);
    }
    return value;
}

__attribute__((noinline, section(".recomp_patch")))
u32 read_midi_u32(Reader *reader) {
    const u8 *const bytes = reader->cursor;
    reader->cursor += 4;
    return (u32)bytes[0] << 24 | (u32)bytes[1] << 16 | (u32)bytes[2] << 8 | bytes[3];
}

__attribute__((noinline, section(".recomp_patch")))
s32 read_midi_s16(Reader *reader) {
    const u8 *const bytes = reader->cursor;
    reader->cursor += 2;
    return (s16)(bytes[0] << 8 | bytes[1]);
}
