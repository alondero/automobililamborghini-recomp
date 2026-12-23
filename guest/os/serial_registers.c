#include "device_io.h"

/* The serial chip's memory, one word at a time.
 *   func_8007D290  runtime 0x8007C690  reads a word
 *   func_8007D2E0  runtime 0x8007C6E0  writes a word
 *   func_80085260  runtime 0x80084660  tells whether a transfer is running
 * Evidence: docs/system-library-source.md. The host answers for the chip, so the
 * game does not use this copy. */

#define SI_STATUS REGISTER(0xa4800018u)
enum { SI_BUSY = 3 };                           /* a transfer or a single access */

s32 func_80085260(void);

s32 func_8007D290(u32 address, u32 *value) {
    if (func_80085260()) return BUSY;
    *value = UNCACHED(address);
    return DONE;
}

s32 func_8007D2E0(u32 address, u32 value) {
    if (func_80085260()) return BUSY;
    UNCACHED(address) = value;
    return DONE;
}

s32 func_80085260(void) {
    return (SI_STATUS & SI_BUSY) != 0;
}
