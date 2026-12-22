#include "game_flow.h"

/* Recovered USA graphics task submit, func_80006018, runtime 0x80005418..
 * 0x8000577C (ROM 0x6018..0x637C). The frame loop calls it on the game thread
 * once the frame's display list is complete. It fills in the scheduler message
 * at the head of the current task slot, sends it and changes slots.
 * Evidence and contracts: docs/race-helpers-source.md. */

/* Scheduler message; the RSP task starts at +0x10. */
typedef struct {
    u32 next;
    u8 unknown_04[4];
    s32 kind;
    u32 framebuffer;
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
_Static_assert(__builtin_offsetof(TaskMessage, reply) == 0x54, "reply");

#define GRAPHICS_TASK 1
#define TASK_MATRICES 0x68
#define TASK_LIST 0x228
#define TASK_REPLY 0x7a28
#define TASK_FRAMEBUFFER 0x7a48
#define BOOT_CODE 0x80086a90u
#define GRAPHICS_CODE 0x80086b60u
#define GRAPHICS_DATA 0x8008f210u
#define RSP_STACK 0x801126c0u
#define RDP_OUTPUT 0x80112ac0u
#define YIELD_BUFFER 0x8011a7d0u
#define REPLY_QUEUE 0x80098788u
#define scheduler_queue U32_AT(0x80098848u)
#define tasks_sent S16_AT(0x80098270u)
#define WAIT 1

void func_80075A60(u32 address, s32 size);      /* write back the data cache */
s32 osSendMesg_recomp(u32 queue, u32 message, s32 wait);
void lambo_task_publish(u32 task);              /* host seam, before the send */

#define slot (TASK_SLOTS + (u32)((s32)task_index * TASK_STRIDE))

__attribute__((section(".recomp_patch")))
void func_80006018(void) {
    func_80075A60(slot + TASK_MATRICES, (s32)(display_list_cursor - slot - TASK_MATRICES));
    /* For the second slot the original writes back addresses outside these two
     * buffers, and the last size is negative, which does nothing. */
    func_80075A60(0x800a6738u + ((u32)(s32)task_index << 25), 0x8000);
    func_80075A60(0x800a2fc0u + (u32)((s32)task_index * 0x14000), 0x500);
    func_80075A60(0x80229cb8u, -0x80);

    TaskMessage *const message = (TaskMessage *)slot;
    message->list = slot + TASK_LIST;
    message->list_size = (display_list_cursor - slot - TASK_LIST) & ~7u;
    message->type = GRAPHICS_TASK;
    message->flags = 0;
    message->boot_code = BOOT_CODE;
    message->boot_size = GRAPHICS_CODE - BOOT_CODE;
    message->code = GRAPHICS_CODE;
    message->data = GRAPHICS_DATA;
    message->data_size = 0x800;
    message->stack = RSP_STACK;
    message->stack_size = 0x400;
    message->output = RDP_OUTPUT;
    message->output_end = RDP_OUTPUT + 32000;
    message->yield = YIELD_BUFFER;
    message->yield_size = 0xc00;
    message->next = 0;
    message->kind = 99;
    message->reply_queue = REPLY_QUEUE;
    message->reply = slot + TASK_REPLY;
    message->framebuffer = U32_AT(slot + TASK_FRAMEBUFFER);

    lambo_task_publish((u32)message + __builtin_offsetof(TaskMessage, type));
    osSendMesg_recomp(scheduler_queue, (u32)message, WAIT);
    ++tasks_sent;
    task_index ^= 1;
}
