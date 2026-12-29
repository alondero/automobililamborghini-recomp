#include "device_io.h"

/* Audio output.
 *   osAiSetFrequency   runtime 0x80078B30  sets the sample rate
 *   osAiSetNextBuffer  runtime 0x80078DD0  queues one buffer
 *   osAiGetLength      runtime 0x80078E80  bytes still to play
 *   audio_queue_full      runtime 0x8007FD50  tells whether two buffers are queued
 * Evidence: docs/system-library-source.md. The host plays the samples itself, so
 * the game does not use this copy. */

#define AI_RAM_ADDRESS REGISTER(0xa4500000u)
#define AI_LENGTH REGISTER(0xa4500004u)
#define AI_CONTROL REGISTER(0xa4500008u)
#define AI_STATUS REGISTER(0xa450000cu)
#define AI_PERIOD REGISTER(0xa4500010u)
#define AI_BIT_PERIOD REGISTER(0xa4500014u)
enum { AI_ENABLE = 1 };
#define AI_FULL 0x80000000u

#define video_clock_rate (*(const s32 *)0x8008d088u)    /* 48681812 on an NTSC console */
#define ended_on_8k (*(u8 *)0x8008d100u)

enum { BITS_PER_SAMPLE = 66, SHORTEST_PERIOD = 2 * BITS_PER_SAMPLE, LONGEST_BIT_PERIOD = 16 };

s32 audio_queue_full(void);

/* Returns the rate the hardware can make, or -1 if `rate` is too high. */
s32 osAiSetFrequency(u32 rate) {
    f32 wanted = (f32)(s32)rate;
    if ((s32)rate < 0) wanted += 4294967296.0f;
    const f32 rounded = (f32)video_clock_rate / wanted + 0.5f;
    const u32 control = float_control();
    const u32 period = float_to_unsigned(rounded);
    set_float_control(control);
    if (period < SHORTEST_PERIOD) return -1;
    u8 bit_period = (u8)(period / BITS_PER_SAMPLE);
    if (bit_period > LONGEST_BIT_PERIOD) bit_period = LONGEST_BIT_PERIOD;
    AI_PERIOD = period - 1;
    AI_BIT_PERIOD = (u32)bit_period - 1;
    AI_CONTROL = AI_ENABLE;
    return video_clock_rate / (s32)period;
}

/* When a buffer ends at 0x2000 past a multiple of 0x4000, the next one is
 * given to the hardware 0x2000 bytes too low. This looks like a way around a
 * hardware fault in a carry out of the low 13 address bits. The mark changes
 * even when the hardware is full and the caller has to try again. */
s32 osAiSetNextBuffer(u32 buffer, u32 size) {
    const u32 start = ended_on_8k ? buffer - 0x2000 : buffer;
    ended_on_8k = ((buffer + size) & 0x3fff) == 0x2000;
    if (audio_queue_full()) return BUSY;
    AI_RAM_ADDRESS = physical_address_of(start);
    AI_LENGTH = size;
    return DONE;
}

u32 osAiGetLength(void) {
    return AI_LENGTH;
}

s32 audio_queue_full(void) {
    return (AI_STATUS & AI_FULL) != 0;
}
