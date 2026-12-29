#include "message_queues.h"
#include "task_slot.h"

/* Recovered USA graphics task submit, submit_graphics_task, runtime 0x80005418..
 * 0x8000577C (ROM 0x6018..0x637C). The frame loop calls it on the game thread
 * once the frame's display list is complete. It fills in the scheduler message
 * at the head of the current task slot, sends it and changes slots.
 * Evidence and contracts: docs/race-helpers-source.md. */

#define GRAPHICS_TASK 1
#define TASK_KIND 99                    /* told apart from the retrace and done messages */
#define GRAPHICS_CODE RSP_BOOT_CODE_END         /* the graphics program follows the boot code */
#define GRAPHICS_DATA 0x8008f210u
#define RSP_STACK 0x801126c0u
#define RDP_OUTPUT 0x80112ac0u
#define RDP_OUTPUT_SIZE 32000
#define YIELD_BUFFER 0x8011a7d0u
#define SCENE_MATRICES 0x800a6738u
#define SCENE_LIGHTS 0x800a2fc0u
#define AFTER_VARIABLES 0x80229cb8u             /* where the loaded pit models start */
#define WAIT 1

void write_back_data_cache(u32 address, s32 size);      /* write back the data cache */
s32 osSendMesg_recomp(u32 queue, u32 message, s32 wait);

__attribute__((section(".recomp_patch")))
void submit_graphics_task(void) {
    write_back_data_cache((u32)this_slot->matrices, (s32)(display_list_cursor - (u32)this_slot->matrices));
    /* For the second slot the original writes back addresses outside these two
     * buffers, and the last size is negative, which does nothing. */
    write_back_data_cache(SCENE_MATRICES + ((u32)(s32)task_index << 25), 0x8000);
    write_back_data_cache(SCENE_LIGHTS + (u32)((s32)task_index * 0x14000), 0x500);
    write_back_data_cache(AFTER_VARIABLES, -0x80);

    TaskSlot *const slot = this_slot;
    TaskMessage *const message = &slot->message;
    message->list = (u32)slot->list;
    message->list_size = (display_list_cursor - (u32)slot->list) & ~7u;
    message->type = GRAPHICS_TASK;
    message->flags = 0;
    message->boot_code = RSP_BOOT_CODE;
    message->boot_size = RSP_BOOT_CODE_END - RSP_BOOT_CODE;
    message->code = GRAPHICS_CODE;
    message->data = GRAPHICS_DATA;
    message->data_size = 0x800;
    message->stack = RSP_STACK;
    message->stack_size = 0x400;
    message->output = RDP_OUTPUT;
    message->output_end = RDP_OUTPUT + RDP_OUTPUT_SIZE;
    message->yield = YIELD_BUFFER;
    message->yield_size = 0xc00;
    message->next = 0;
    message->kind = TASK_KIND;
    message->reply_queue = SCHEDULER_MESSAGES;
    message->reply = (u32)&slot->done_message;
    message->framebuffer = slot->picture;

    lambo_task_publish((u32)&message->type);
    osSendMesg_recomp(scheduler_queue, (u32)message, WAIT);
    ++tasks_in_flight;
    task_index ^= 1;
}
