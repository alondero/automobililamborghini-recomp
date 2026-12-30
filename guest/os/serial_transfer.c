#include "device_io.h"

/* The serial interface's 64-byte transfer, and the Rumble Pak motor switch that
 * is built on it.
 *   start_serial_transfer  runtime 0x8007EB80  starts a transfer
 *   rumble_motor_off  runtime 0x80079F10  motor off
 *   rumble_motor_on  runtime 0x8007A078  motor on
 * Evidence: docs/system-library-source.md. The host answers the requests and
 * drives the motor itself, so the game does not use this copy. The requests are
 * made by guest/serial_ports.c and guest/pak_blocks.c. */

#define SI_RAM_ADDRESS REGISTER(0xa4800000u)
#define SI_FETCH REGISTER(0xa4800004u)          /* a write starts the transfer */
#define SI_SEND REGISTER(0xa4800010u)
#define INTERFACE_MEMORY 0x1fc007c0u
#define BUFFER_SIZE 64

enum { FETCH_ANSWERS = 0, SEND_REQUESTS = 1 };

#define last_request (*(u8 *)0x8011c680u)
enum { REQUEST_PAK_WRITE = 3 };
#define ACCESSORY_BUFFER 0x8011c6d0u
/* One prepared request per port: a block of zeros or ones for the motor. */
#define motor_off_request(port) (0x8011c710u + (u32)((port) * BUFFER_SIZE))
#define motor_on_request(port) (0x8011c810u + (u32)((port) * BUFFER_SIZE))

/* The checksums that the pad answers for those blocks. */
enum { OFF_CHECKSUM = 0, ON_CHECKSUM = 0xeb };
enum { NO_CONTACT = 4 };

typedef struct {
    s32 status;
    MessageQueue *queue;                        /* gets a message after each transfer */
    s32 port;
} RumblePak;

/* A block write after its answer; see guest/pak_blocks.c. */
typedef struct {
    u8 filler, send_size, answer_size, command;
    u8 address[2];
    u8 data[32];
    u8 data_checksum;
    u8 filler_end;
} BlockRequest;

s32 serial_bus_busy(void);                        /* tells whether a transfer is running */
void drop_data_cache(u32 at, s32 size);           /* drops data cache lines */
void take_serial_lock(void);                       /* takes the serial lock */
void release_serial_lock(void);                       /* gives it back */

/* Starts a transfer between a buffer and the interface's memory. It does not
 * wait. The cache lines of a buffer to be filled are dropped after the start,
 * so nothing may touch the buffer until the transfer is over. */
s32 start_serial_transfer(s32 direction, u32 buffer) {
    if (serial_bus_busy()) return BUSY;
    if (direction == SEND_REQUESTS) write_back_data_cache((void *)buffer, BUFFER_SIZE);
    SI_RAM_ADDRESS = physical_address_of(buffer);
    if (direction == FETCH_ANSWERS) SI_FETCH = INTERFACE_MEMORY;
    else SI_SEND = INTERFACE_MEMORY;
    if (direction == FETCH_ANSWERS) drop_data_cache(buffer, BUFFER_SIZE);
    return DONE;
}

/* Sends a prepared request and checks the answer. The interface puts its errors
 * in the top two bits of the answer size. */
static s32 switch_motor(const RumblePak *pak, u32 request, u8 checksum) {
    take_serial_lock();
    last_request = REQUEST_PAK_WRITE;
    start_serial_transfer(SEND_REQUESTS, request);
    osRecvMesg(pak->queue, 0, WAIT);
    start_serial_transfer(FETCH_ANSWERS, ACCESSORY_BUFFER);
    osRecvMesg(pak->queue, 0, WAIT);

    const u8 *at = (const u8 *)ACCESSORY_BUFFER;
    for (s32 i = 0; i < pak->port; ++i) ++at;   /* one byte for each port skipped */
    const BlockRequest *answer = (const BlockRequest *)at;
    s32 result = (answer->answer_size & 0xc0) >> 4;
    if (result == 0 && answer->data_checksum != checksum) result = NO_CONTACT;
    release_serial_lock();
    return result;
}

s32 rumble_motor_off(const RumblePak *pak) {
    return switch_motor(pak, motor_off_request(pak->port), OFF_CHECKSUM);
}
s32 rumble_motor_on(const RumblePak *pak) {
    return switch_motor(pak, motor_on_request(pak->port), ON_CHECKSUM);
}
