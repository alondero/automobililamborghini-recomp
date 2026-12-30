#include "device_io.h"

/* Tasks for the RSP, and lists for the RDP.
 *   osSpTaskLoad      runtime 0x8007E81C  copies a task and its boot code to the RSP
 *   osSpTaskStartGo   runtime 0x8007E9AC  runs it
 *   osSpTaskYield     runtime 0x8007EAA0  asks the running task to stop early
 *   osSpTaskYielded   runtime 0x8007E580  tells whether it did
 *   copy_task_with_physical_addresses     runtime 0x8007E700  copies a task with physical addresses
 *   start_rdp_list     runtime 0x8007E9F0  gives the RDP a list
 *   read_rsp_status, write_rsp_status, set_rsp_program_counter, start_rsp_transfer, rsp_transfer_busy,
 *   rdp_transfer_busy     runtime 0x80085930..0x80085D8C  single registers
 * Evidence: docs/system-library-source.md. The host runs the tasks itself, so
 * the game does not use this copy. */

#define SP_ADDRESS REGISTER(0xa4040000u)
#define SP_RAM_ADDRESS REGISTER(0xa4040004u)
#define SP_LOAD_LENGTH REGISTER(0xa4040008u)    /* RAM to RSP; the write starts it */
#define SP_STORE_LENGTH REGISTER(0xa404000cu)   /* RSP to RAM */
#define SP_STATUS REGISTER(0xa4040010u)
#define SP_PROGRAM_COUNTER REGISTER(0xa4080000u)
/* Reading SP_STATUS. The signals are flags between the CPU and RSP programs:
 * the CPU raises signal 0 to ask for a yield, and signal 1 tells that the task
 * did yield. */
enum { HALTED = 0x001, TRANSFERRING = 0x01c, YIELD_ASKED = 0x080, YIELDED = 0x100 };
/* Writing it sets and clears bits, a pair for each. */
enum { CLEAR_HALT = 0x001, CLEAR_BROKE = 0x004, CLEAR_STEP = 0x020, SET_BREAK_INTERRUPT = 0x100,
       CLEAR_SIGNAL_0 = 0x200, SET_SIGNAL_0 = 0x400, CLEAR_SIGNAL_1 = 0x800, CLEAR_SIGNAL_2 = 0x2000 };

#define DP_START REGISTER(0xa4100000u)
#define DP_END REGISTER(0xa4100004u)            /* the write starts it */
#define DP_STATUS REGISTER(0xa410000cu)
enum { LIST_IN_RSP_MEMORY = 0x001, CLEAR_LIST_IN_RSP_MEMORY = 0x001, DP_TRANSFERRING = 0x100 };

#define RSP_DATA_END 0x04000fc0u                /* the task is at the end of data memory */
#define RSP_PROGRAM 0x04001000u
enum { TO_RAM = 0, TO_RSP = 1 };

typedef struct {
    u32 type;
    u32 flags;
    u32 boot, boot_size;
    u32 program, program_size;  /* 10 */
    u32 data, data_size;
    u32 stack, stack_size;      /* 20 */
    u32 output, output_end;
    u32 list, list_size;        /* 30 */
    u32 yielded, yielded_size;
} RspTask;
_Static_assert(sizeof(RspTask) == 0x40, "task layout");
enum { TASK_RESUMES = 0x1, TASK_UNKNOWN_2 = 0x2, TASK_PROGRAM_IN_YIELDED = 0x4 };
#define YIELDED_PROGRAM 0xbfcu                  /* where a yielding task keeps its program's address */
#define loaded_task ((RspTask *)0x8011dc90u)

void *copy_memory(const void *from, void *to, s32 size);
RspTask *copy_task_with_physical_addresses(const RspTask *task);
u32 read_rsp_status(void);
void write_rsp_status(u32 bits);
s32 set_rsp_program_counter(u32 address);
s32 start_rsp_transfer(s32 direction, u32 rsp_address, u32 ram_address, u32 size);
s32 rsp_transfer_busy(void);
s32 rdp_transfer_busy(void);

static inline void make_physical(u32 *address) {
    if (*address) *address = physical_address_of(*address);
}

RspTask *copy_task_with_physical_addresses(const RspTask *task) {
    RspTask *const copy = loaded_task;
    copy_memory(task, copy, sizeof(RspTask));
    make_physical(&copy->program);
    make_physical(&copy->data);
    make_physical(&copy->stack);
    make_physical(&copy->output);
    make_physical(&copy->output_end);
    make_physical(&copy->list);
    make_physical(&copy->yielded);
    return copy;
}

void osSpTaskLoad(RspTask *task) {
    RspTask *const copy = copy_task_with_physical_addresses(task);
    if (copy->flags & TASK_RESUMES) {
        copy->data = copy->yielded;
        copy->data_size = copy->yielded_size;
        task->flags &= ~(u32)TASK_RESUMES;
        if (copy->flags & TASK_PROGRAM_IN_YIELDED) copy->program = UNCACHED(task->yielded + YIELDED_PROGRAM);
    }
    write_back_data_cache(copy, sizeof(RspTask));
    write_rsp_status(CLEAR_SIGNAL_0 | CLEAR_SIGNAL_1 | CLEAR_SIGNAL_2 | SET_BREAK_INTERRUPT);
    while (set_rsp_program_counter(RSP_PROGRAM) == BUSY) {}
    while (start_rsp_transfer(TO_RSP, RSP_DATA_END, (u32)copy, sizeof(RspTask)) == BUSY) {}
    while (rsp_transfer_busy()) {}
    while (start_rsp_transfer(TO_RSP, RSP_PROGRAM, copy->boot, copy->boot_size) == BUSY) {}
}

void osSpTaskStartGo(RspTask *task) {
    (void)task;
    while (rsp_transfer_busy()) {}
    write_rsp_status(CLEAR_HALT | CLEAR_BROKE | CLEAR_STEP | SET_BREAK_INTERRUPT);
}

void osSpTaskYield(void) {
    write_rsp_status(SET_SIGNAL_0);
}

/* A task that yielded is marked, so that the next load resumes it. */
u32 osSpTaskYielded(RspTask *task) {
    const u32 status = read_rsp_status();
    const u32 yielded = (status & YIELDED) != 0;
    if (status & YIELD_ASKED) {
        task->flags |= yielded;
        task->flags &= ~(u32)TASK_UNKNOWN_2;
    }
    return yielded;
}

s32 start_rdp_list(u32 list, u64 size) {
    if (rdp_transfer_busy()) return BUSY;
    DP_STATUS = CLEAR_LIST_IN_RSP_MEMORY;
    while (DP_STATUS & LIST_IN_RSP_MEMORY) {}
    DP_START = physical_address_of(list);
    DP_END = physical_address_of(list) + (u32)size;
    return DONE;
}

u32 read_rsp_status(void) {
    return SP_STATUS;
}

void write_rsp_status(u32 bits) {
    SP_STATUS = bits;
}

s32 set_rsp_program_counter(u32 address) {
    if (!(SP_STATUS & HALTED)) return BUSY;
    SP_PROGRAM_COUNTER = address;
    return DONE;
}

s32 start_rsp_transfer(s32 direction, u32 rsp_address, u32 ram_address, u32 size) {
    if (rsp_transfer_busy()) return BUSY;
    SP_ADDRESS = rsp_address;
    SP_RAM_ADDRESS = physical_address_of(ram_address);
    if (direction == TO_RAM) SP_STORE_LENGTH = size - 1;
    else SP_LOAD_LENGTH = size - 1;
    return DONE;
}

s32 rsp_transfer_busy(void) {
    return (SP_STATUS & TRANSFERRING) != 0;
}

s32 rdp_transfer_busy(void) {
    return (DP_STATUS & DP_TRANSFERRING) != 0;
}
