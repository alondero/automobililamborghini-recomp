#include "race_world.h"

/* Recovered USA controller polling, runtime 0x80074130..0x80074388. The game
 * sends one request block to the controller hardware and later unpacks the
 * replies from the same buffer. Evidence: docs/device-code-source.md. */

#define PADS __attribute__((noinline, section(".recomp_patch")))

void func_8007F710(void);                       /* take the controller hardware */
void func_8007F754(void);                       /* give it back */
s32 func_8007F780(s32 to_hardware, void *block);    /* start a 64-byte transfer */
s32 osRecvMesg_recomp(void *queue, void **message, s32 wait);

/* One controller's part of the block. The hardware replaces the reply. */
typedef struct {
    u8 filler;
    u8 bytes_sent, bytes_wanted;    /* the hardware sets the top bits on failure */
    u8 command;
    u16 buttons;
    s8 stick_x, stick_y;
} PadRecord;
_Static_assert(sizeof(PadRecord) == 8, "PadRecord stride");
#define FAILED 0xc0
#define READ_PAD 1
#define END_OF_BLOCK 0xfe

/* What the game reads. A failed controller keeps its older values. */
typedef struct {
    u16 buttons;
    s8 stick_x, stick_y;
    u8 error;
    u8 unused;
} Pad;
_Static_assert(sizeof(Pad) == 6, "Pad stride");

#define BLOCK_WORDS 16
#define pad_block ((u32 *)0x8011c640u)
#define pad_records ((PadRecord *)0x8011c640u)
#define last_request U8_AT(0x8011c680u)
#define pad_ports U8_AT(0x8011c681u)

/* Writes one request per port. */
PADS void func_80074E9C(void) {
    static const PadRecord request = { 0xff, 1, 4, READ_PAD, 0xffff, -1, -1 };
    for (s32 i = 0; i < BLOCK_WORDS; ++i) pad_block[i] = 0;
    pad_block[BLOCK_WORDS - 1] = 1;
    s32 port;
    for (port = 0; port < pad_ports; ++port) pad_records[port] = request;
    pad_records[port].filler = END_OF_BLOCK;
}

/* Sends the request unless it was the last one sent, then starts the reply.
 * The caller waits for the reply on the same queue. */
PADS s32 func_80074D30(void *queue) {
    func_8007F710();
    if (last_request != READ_PAD) {
        func_80074E9C();
        func_8007F780(1, pad_block);
        osRecvMesg_recomp(queue, 0, 1);
    }
    for (s32 i = 0; i < BLOCK_WORDS; ++i) pad_block[i] = 0xff;
    pad_block[BLOCK_WORDS - 1] = 0;
    const s32 result = func_8007F780(0, pad_block);
    last_request = READ_PAD;
    func_8007F754();
    return result;
}

PADS void func_80074DF4(Pad *pads) {
    for (s32 port = 0; port < pad_ports; ++port) {
        const PadRecord reply = pad_records[port];
        pads[port].error = (reply.bytes_wanted & FAILED) >> 4;
        if (pads[port].error) continue;
        pads[port].buttons = reply.buttons;
        pads[port].stick_x = reply.stick_x;
        pads[port].stick_y = reply.stick_y;
    }
}
