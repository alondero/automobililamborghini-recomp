#include "thread.h"

/* System start-up, runtime 0x80072F40. BootMain calls it before anything else.
 * Evidence: docs/system-library-source.md. The host does its own start-up, so the
 * game does not use this copy. */

#define system_started (*(u32 *)0x8011b3d0u)
#define clock_rate (*(u64 *)0x8008d080u)        /* units per second; 62.5 million in the ROM */
#define video_clock_rate (*(u32 *)0x8008d088u)

/* Left in low RAM by the console's boot code. */
#define television_type (*(u32 *)0x80000300u)
#define warm_start (*(u32 *)0x8000030cu)        /* 0 after power-on, else after the reset button */
#define RESET_NOTES 0x8000031cu                 /* survives a reset */
enum { RESET_NOTES_SIZE = 0x40 };
enum { TELEVISION_PAL = 0, TELEVISION_MPAL = 2 };
enum { VIDEO_CLOCK_PAL = 49656530, VIDEO_CLOCK_NTSC = 48681812, VIDEO_CLOCK_MPAL = 48628316 };

#define STATUS_FPU 0x20000000u
#define FPU_FLUSH_AND_INVALID 0x01000800u
#define PIF_COMMAND 0x1fc007fcu                 /* last word of the serial chip's memory */
enum { PIF_BOOT_DONE = 8 };                     /* without it the chip stops the console */
enum { ROM_CLOCK_RATE = 4 };                    /* offset in the ROM header */

/* Exceptions enter at four addresses, 0x80 bytes apart. */
#define EXCEPTION_ENTRY 0x80000000u
enum { ENTRIES = 4, ENTRY_STRIDE = 0x80, ENTRIES_SIZE = 0x190 };
typedef struct { u32 code[4]; } ExceptionEntry;
extern const ExceptionEntry handle_exception;      /* guest/os/exceptions.s */

void __osSetSR(u32 status);
u32 read_status_register(void);                        /* reads that register */
u32 swap_float_control(u32 control);                 /* sets the floating-point control register */
s32 read_serial_word(u32 address, u32 *value);     /* reads the serial chip; nonzero while it is busy */
s32 write_serial_word(u32 address, u32 value);      /* writes it, the same way */
void write_back_data_cache(u32 start, s32 size);        /* data cache to RAM */
void drop_code_cache(u32 start, s32 size);        /* drops the code cache */
void write_translation_entry_31(void);                       /* writes translation entry 31 */
s32 read_rom_word(u32 offset, u32 *value);      /* reads a ROM word */
void clear_memory(u32 start, s32 size);        /* clears memory */

void __osInitialize_common(void) {
    u32 command;
    u32 rom_clock_rate = 0;

    system_started = 1;
    __osSetSR(read_status_register() | STATUS_FPU);
    swap_float_control(FPU_FLUSH_AND_INVALID);
    while (read_serial_word(PIF_COMMAND, &command) != 0) {}
    while (write_serial_word(PIF_COMMAND, command | PIF_BOOT_DONE) != 0) {}

    for (u32 i = 0; i < ENTRIES; ++i)
        *(ExceptionEntry *)(EXCEPTION_ENTRY + i * ENTRY_STRIDE) = handle_exception;
    write_back_data_cache(EXCEPTION_ENTRY, ENTRIES_SIZE);
    drop_code_cache(EXCEPTION_ENTRY, ENTRIES_SIZE);
    write_translation_entry_31();

    /* The low four bits of the header word are not part of the rate. A ROM
     * without a rate keeps the default. The processor's counter runs at 3/4 of it. */
    read_rom_word(ROM_CLOCK_RATE, &rom_clock_rate);
    rom_clock_rate &= ~0xfu;
    if (rom_clock_rate != 0) clock_rate = rom_clock_rate;
    clock_rate = clock_rate * 3 / 4;

    if (warm_start == 0) clear_memory(RESET_NOTES, RESET_NOTES_SIZE);

    if (television_type == TELEVISION_PAL) video_clock_rate = VIDEO_CLOCK_PAL;
    else if (television_type == TELEVISION_MPAL) video_clock_rate = VIDEO_CLOCK_MPAL;
    else video_clock_rate = VIDEO_CLOCK_NTSC;
}
