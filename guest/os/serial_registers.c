#include "device_io.h"

/* The serial chip's memory, one word at a time.
 *   read_serial_word  runtime 0x8007C690  reads a word
 *   write_serial_word  runtime 0x8007C6E0  writes a word
 *   serial_bus_busy  runtime 0x80084660  tells whether a transfer is running
 * Evidence: docs/system-library-source.md. The host answers for the chip, so the
 * game does not use this copy. */

#define SI_STATUS REGISTER(0xa4800018u)
enum { SI_BUSY = 3 };                           /* a transfer or a single access */

s32 serial_bus_busy(void);

s32 read_serial_word(u32 address, u32 *value) {
    if (serial_bus_busy()) return BUSY;
    *value = UNCACHED(address);
    return DONE;
}

s32 write_serial_word(u32 address, u32 value) {
    if (serial_bus_busy()) return BUSY;
    UNCACHED(address) = value;
    return DONE;
}

s32 serial_bus_busy(void) {
    return (SI_STATUS & SI_BUSY) != 0;
}
