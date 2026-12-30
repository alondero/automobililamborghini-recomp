/* Device registers and calls shared by the recovered video, cartridge, graphics
 * task, audio and serial code. Evidence: docs/system-library-source.md. */
#pragma once
#include "thread.h"

#define REGISTER(address) (*(volatile u32 *)(u32)(address))
#define UNCACHED(address) REGISTER((u32)(address) | 0xa0000000u)
#define PHYSICAL_MASK 0x1fffffffu

/* The cartridge bus. A read of the status gives the first two, a write takes the third. */
#define PI_STATUS REGISTER(0xa4600010u)
enum { PI_TRANSFER_BUSY = 1, PI_BUSY = 3, PI_CLEAR_INTERRUPT = 2 };

enum { NO_WAIT = 0, WAIT = 1 };
enum { DONE = 0, BUSY = -1 };

s32 osRecvMesg(MessageQueue *queue, u32 *target, s32 wait);
u32 physical_address_of(u32 address);                 /* physical address */
void clear_memory(void *at, s32 size);         /* clears memory */
void write_back_data_cache(void *at, s32 size);         /* data cache to RAM */

/* The compiler of the original turns a float into an unsigned number with the
 * rounding mode set to "toward zero", in two tries: numbers from 2^31 do not fit
 * a signed word, so the second one is made 2^31 smaller. What fits neither
 * becomes 0xFFFFFFFF. The caller restores the control register. */
static inline u32 float_control(void) {
    u32 control;
    __asm__ volatile("cfc1 %0, $31" : "=r"(control) : : "memory");
    return control;
}
static inline void set_float_control(u32 control) {
    __asm__ volatile("ctc1 %0, $31" : : "r"(control) : "memory");
}
static inline s32 convert(f32 value, u32 *faults) {
    s32 result;
    f32 word;
    set_float_control(1);                       /* toward zero, no faults noted */
    __asm__ volatile("cvt.w.s %0, %1" : "=f"(word) : "f"(value));
    *faults = float_control() & 0x78u;
    __asm__("mfc1 %0, %1" : "=r"(result) : "f"(word));
    return result;
}
static inline u32 float_to_unsigned(f32 value) {
    u32 faults;
    s32 result = convert(value, &faults);
    if (faults == 0) return result < 0 ? 0xffffffffu : (u32)result;
    result = convert(value - 2147483648.0f, &faults);
    return faults == 0 ? (u32)result | 0x80000000u : 0xffffffffu;
}
