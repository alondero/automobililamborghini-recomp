#include "race_world.h"
#include "serial_buffers.h"

/* Recovered USA controller polling, runtime 0x80074130..0x80074388. The game
 * sends one request block to the controller hardware and later unpacks the
 * replies from the same buffer. Evidence: docs/device-code-source.md. */

#define PADS __attribute__((noinline, section(".recomp_patch")))

void take_serial_lock(void);                       /* take the controller hardware */
void release_serial_lock(void);                       /* give it back */
s32 start_serial_transfer(s32 to_hardware, void *block);    /* start a 64-byte transfer */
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


#define BLOCK_WORDS 16
#define pad_block ((u32 *)PAD_BUFFER)
#define pad_records ((PadRecord *)PAD_BUFFER)

/* Writes one request per port. */
PADS void pack_controller_requests(void) {
    static const PadRecord request = { 0xff, 1, 4, READ_PAD, 0xffff, -1, -1 };
    for (s32 i = 0; i < BLOCK_WORDS; ++i) pad_block[i] = 0;
    pad_block[BLOCK_WORDS - 1] = 1;
    s32 port;
    for (port = 0; port < pad_port_count; ++port) pad_records[port] = request;
    pad_records[port].filler = END_OF_BLOCK;
}

/* Sends the request unless it was the last one sent, then starts the reply.
 * The caller waits for the reply on the same queue. */
PADS s32 start_reading_controllers(void *queue) {
    take_serial_lock();
    if (last_request != READ_PAD) {
        pack_controller_requests();
        start_serial_transfer(1, pad_block);
        osRecvMesg_recomp(queue, 0, 1);
    }
    for (s32 i = 0; i < BLOCK_WORDS; ++i) pad_block[i] = 0xff;
    pad_block[BLOCK_WORDS - 1] = 0;
    const s32 result = start_serial_transfer(0, pad_block);
    last_request = READ_PAD;
    release_serial_lock();
    return result;
}

PADS void unpack_controller_replies(Pad *pads) {
    for (s32 port = 0; port < pad_port_count; ++port) {
        const PadRecord reply = pad_records[port];
        pads[port].error = (reply.bytes_wanted & FAILED) >> 4;
        if (pads[port].error) continue;
        pads[port].buttons = reply.buttons;
        pads[port].stick_x = reply.stick_x;
        pads[port].stick_y = reply.stick_y;
    }
}
