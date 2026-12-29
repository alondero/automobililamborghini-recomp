#ifndef LAMBO_GUEST_TASK_SLOT_H
#define LAMBO_GUEST_TASK_SLOT_H

#include "guest_globals.h"

/* What the scheduler receives for one RSP task; the task itself starts at
 * `type`. Senders are guest/task_submit.c and guest/audio_thread.c, and
 * guest/task_scheduler.c has the scheduler's own view of it. */
typedef struct {
    u32 next;
    u8 unknown_04[4];
    s32 kind;
    u32 framebuffer;                    /* graphics only */
    u32 type, flags;
    u32 boot_code, boot_size;
    u32 code;
    u8 unknown_24[4];
    u32 data, data_size;
    u32 stack, stack_size;
    u32 output, output_end;
    u32 list, list_size;
    u32 yield, yield_size;
    u32 reply_queue, reply;
} TaskMessage;
_Static_assert(__builtin_offsetof(TaskMessage, type) == 0x10, "type");
_Static_assert(__builtin_offsetof(TaskMessage, data) == 0x28, "data");
_Static_assert(__builtin_offsetof(TaskMessage, list) == 0x40, "list");
_Static_assert(sizeof(TaskMessage) == 0x58, "TaskMessage");

/* Everything one frame needs. The game builds one slot while the RSP draws the
 * other; `task_index` is the one being built. */
#define VIEW_MATRICES 3                 /* the first view matrix; one for each view follows */
typedef struct {
    TaskMessage message;
    u8 unknown_58[0x10];
    s32 matrices[7][16];                /* projections first, then the view matrices */
    u32 list[0x1e00];                   /* the display list */
    s16 done_message;                   /* comes back when the picture is finished */
    u8 unknown_7a2a[0x1e];
    u32 picture;                        /* its frame buffer */
    u8 unknown_7a4c[4];
} TaskSlot;
_Static_assert(__builtin_offsetof(TaskSlot, matrices) == 0x68, "matrices");
_Static_assert(__builtin_offsetof(TaskSlot, list) == 0x228, "display list");
_Static_assert(__builtin_offsetof(TaskSlot, done_message) == 0x7a28, "done_message");
_Static_assert(__builtin_offsetof(TaskSlot, picture) == 0x7a48, "picture");
_Static_assert(sizeof(TaskSlot) == 0x7a50, "TaskSlot stride");

#define task_slots ((TaskSlot *)0x800bf1d8u)
#define this_slot (&task_slots[task_index])
/* The matrices of the slot being built, as addresses. */
#define task_matrix(number) (task_matrices + (u32)((s32)(number) * 64))
/* The projection of a view when two players split the screen; views count from 1. */
#define split_projection(view) (task_matrix(view) - 64)
#define this_view_matrix task_matrix(VIEW_MATRICES + task_view)

#endif
