#include "race_world.h"

/* Recovered USA Controller Pak block transfers, runtime 0x8007A1E4..0x8007A524
 * and 0x800832FC..0x80084660 without the file system between them: reading and
 * writing one block of 32 bytes, the two checksums, the bank switch and opening
 * a Rumble Pak. The transfer itself, start_serial_transfer, is a host function in the
 * port. Evidence: docs/save-code-source.md. */

#define PAK __attribute__((noinline, section(".recomp_patch")))

#define WAIT 1
#define BLOCK_SIZE 32

/* Results shared by all of the Pak driver. */
enum {
    PAK_OK = 0, PAK_NONE = 1, PAK_CHANGED = 2, PAK_NO_CONTACT = 4, PAK_NOT_THIS_KIND = 11,
};

/* What the transfer buffer was last used for. */
enum { REQUEST_PAK_READ = 2, REQUEST_PAK_WRITE = 3 };

/* A transfer buffer is 64 bytes: the requests, and in its last word 1 when the
 * interface is to carry them out. The answers replace the requests. */
#define BUFFER_SIZE 64
#define BUFFER_WORDS 16
#define RUN_REQUESTS 1
#define END_OF_REQUESTS 0xfe
#define FILLER 0xff
#define SKIP_PORT 0
#define ACCESSORY_BUFFER 0x8011c6d0u
enum { FETCH_ANSWERS = 0, SEND_REQUESTS = 1 };
/* The interface puts its errors above the answer size. */
#define ANSWER_ERROR(size) (((size) & 0xc0) >> 4)

/* One block: the address with its checksum, the data, and its checksum. For a
 * read the pad answers the data, for a write only the checksum. */
typedef struct {
    u8 filler, send_size, answer_size, command;
    u8 address[2];
    u8 data[BLOCK_SIZE];
    u8 data_checksum;
    u8 filler_end;              /* the interface reads it as the next request */
} BlockRequest;
_Static_assert(sizeof(BlockRequest) == 40, "BlockRequest");
enum { COMMAND_READ = 2, COMMAND_WRITE = 3 };

/* The driver's record of a Pak; the file system's fields are left out. */
typedef struct {
    s32 status;
    void *queue;
    s32 port;
    u8 unknown_0c[0x59];
    u8 bank;                    /* the bank switched in */
    u8 unknown_66[2];
} Pak;
_Static_assert(__builtin_offsetof(Pak, bank) == 0x65, "bank");

/* Addresses past the memory. */
#define BANK_SWITCH (0x8000 / BLOCK_SIZE)       /* the answer also names the accessory */
#define MOTOR_SWITCH (0xc000 / BLOCK_SIZE)
#define RUMBLE_PAK 0x80
/* Blocks 1 to 6 hold the Pak's identity. Only a forced write reaches them. */
#define FIRST_LABEL_BLOCK 7
#define FORCED 1

#define motor_off_data ((u8 *)0x8011c910u)
#define motor_on_data ((u8 *)0x8011c930u)
#define motor_off_request(port) ((void *)(0x8011c710u + (u32)((port) * BUFFER_SIZE)))
#define motor_on_request(port) ((void *)(0x8011c810u + (u32)((port) * BUFFER_SIZE)))

s32 osRecvMesg_recomp(void *queue, u32 *message, s32 wait);
void take_serial_lock(void);                                   /* takes the serial lock */
void release_serial_lock(void);                                   /* gives it back */
s32 start_serial_transfer(s32 direction, u32 buffer);               /* starts one transfer */
s32 port_accessory_status(void *queue, s32 port);                   /* accessory status of one port */

/* Checksum of a block number: the 11 bits of the number and five zero bits,
 * divided by x^5 + x^4 + x^2 + 1. */
PAK s32 pak_address_checksum(s32 block) {
    u8 checksum = 0;
    u16 bits = (u16)block;
    for (s32 i = 0; i < 16; ++i) {
        const u8 divisor = checksum & 0x10 ? 0x15 : 0;
        checksum = (u8)(checksum << 1 | (bits & 0x400 ? 1 : 0));
        checksum ^= divisor;
        bits <<= 1;
    }
    return checksum & 0x1f;
}

/* Checksum of a block's data: the 32 bytes and one zero byte, divided by
 * x^8 + x^7 + x^2 + 1. */
PAK s32 pak_data_checksum(const u8 *data) {
    u8 checksum = 0;
    for (s32 i = 0; i <= BLOCK_SIZE; ++i, ++data) {
        for (s32 bit = 7; bit >= 0; --bit) {
            const u8 divisor = checksum & 0x80 ? 0x85 : 0;
            checksum <<= 1;
            if (i != BLOCK_SIZE && (*data & (1 << bit))) checksum |= 1;
            checksum ^= divisor;
        }
    }
    return checksum;
}

/* Puts one block request for a port into an empty buffer. */
static void stage_block(void *buffer, s32 port, s32 block, s32 command, const u8 *data) {
    BlockRequest request;
    u32 *const words = buffer;
    u8 *at = buffer;
    const s32 address = pak_address_checksum((u16)block) | (u16)block << 5;

    for (s32 i = 0; i < BUFFER_WORDS - 1; ++i) words[i] = 0;
    words[BUFFER_WORDS - 1] = RUN_REQUESTS;
    request.filler = FILLER;
    request.send_size = command == COMMAND_READ ? 3 : 3 + BLOCK_SIZE;
    request.answer_size = command == COMMAND_READ ? BLOCK_SIZE + 1 : 1;
    request.command = (u8)command;
    request.address[0] = (u8)(address >> 8);
    request.address[1] = (u8)address;
    for (s32 i = 0; i < BLOCK_SIZE; ++i) request.data[i] = command == COMMAND_READ ? FILLER : data[i];
    request.data_checksum = FILLER;
    request.filler_end = FILLER;    /* the original leaves a stray stack byte here */

    for (s32 i = 0; i < port; ++i) *at++ = SKIP_PORT;
    *(BlockRequest *)at = request;
    at[sizeof(BlockRequest)] = END_OF_REQUESTS;
}

PAK void stage_pak_read(s32 port, s32 block) {
    stage_block((void *)ACCESSORY_BUFFER, port, block, COMMAND_READ, 0);
}
PAK void stage_pak_write(s32 port, s32 block, const u8 *data) {
    stage_block((void *)ACCESSORY_BUFFER, port, block, COMMAND_WRITE, data);
}
/* The same write into a buffer of its own, for the motor. */
PAK void stage_motor_request(s32 port, s32 block, const u8 *data, void *buffer) {
    stage_block(buffer, port, block, COMMAND_WRITE, data);
}

static const BlockRequest *answer_of(s32 port) {
    u32 at = ACCESSORY_BUFFER;
    if (port > 0) at += (u32)port;
    return (const BlockRequest *)at;
}

/* Sends the staged request, then fetches the answer up to four times. A bad
 * checksum with the Pak still there asks for another try, but the status query
 * in between has replaced the request, so the later tries cannot see the block.
 * A read has no `written` data and copies the answer to `read`. */
static s32 transfer_block(void *queue, s32 port, const u8 *written, u8 *read) {
    s32 result, tries = 2;
    start_serial_transfer(SEND_REQUESTS, ACCESSORY_BUFFER);
    osRecvMesg_recomp(queue, 0, WAIT);
    do {
        start_serial_transfer(FETCH_ANSWERS, ACCESSORY_BUFFER);
        osRecvMesg_recomp(queue, 0, WAIT);
        const BlockRequest answer = *answer_of(port);
        result = ANSWER_ERROR(answer.answer_size);
        if (result != 0) {
            result = PAK_NONE;
        } else if (pak_data_checksum(written ? written : answer.data) != answer.data_checksum) {
            result = port_accessory_status(queue, port);
            if (result != PAK_OK) break;
            result = PAK_NO_CONTACT;
        } else if (!written) {
            for (s32 i = 0; i < BLOCK_SIZE; ++i) read[i] = answer.data[i];
        }
    } while (result == PAK_NO_CONTACT && tries-- >= 0);
    release_serial_lock();
    return result;
}

/* Reads one block. */
PAK s32 read_pak_block(void *queue, s32 port, s32 block, u8 *data) {
    take_serial_lock();
    last_request = REQUEST_PAK_READ;
    stage_pak_read(port, (u16)block);
    return transfer_block(queue, port, 0, data);
}

/* Writes one block. A write to the identity that is not forced does nothing
 * and reports success. */
PAK s32 write_pak_block(void *queue, s32 port, s32 block, const u8 *data, s32 force) {
    if (force != FORCED && (u16)block < FIRST_LABEL_BLOCK && (u16)block != 0) return PAK_OK;
    take_serial_lock();
    last_request = REQUEST_PAK_WRITE;
    stage_pak_write(port, (u16)block, data);
    return transfer_block(queue, port, data, 0);
}

/* Switches the bank of the record in. */
PAK s32 switch_pak_bank(Pak *pak) {
    u8 data[BLOCK_SIZE];
    for (s32 i = 0; i < BLOCK_SIZE; ++i) data[i] = pak->bank;
    return write_pak_block(pak->queue, pak->port, BANK_SWITCH, data, 0);
}

/* Opens a Rumble Pak: it answers 0x80 at the bank switch. Then stages the two
 * motor requests of the port, on and off. */
PAK s32 open_rumble_pak(void *queue, Pak *pak, s32 port) {
    u8 data[BLOCK_SIZE];
    s32 result;
    pak->queue = queue;
    pak->port = port;
    pak->status = 0;
    pak->bank = RUMBLE_PAK;

    for (s32 i = 0; i < BLOCK_SIZE; ++i) data[i] = RUMBLE_PAK;
    result = write_pak_block(queue, port, BANK_SWITCH, data, 0);
    if (result == PAK_CHANGED) result = write_pak_block(queue, port, BANK_SWITCH, data, 0);
    if (result != PAK_OK) return result;
    result = read_pak_block(queue, port, BANK_SWITCH, data);
    if (result == PAK_CHANGED) result = PAK_NO_CONTACT;
    if (result != PAK_OK) return result;
    if (data[BLOCK_SIZE - 1] != RUMBLE_PAK) return PAK_NOT_THIS_KIND;

    for (s32 i = 0; i < BLOCK_SIZE; ++i) {
        motor_on_data[i] = 1;
        motor_off_data[i] = 0;
    }
    stage_motor_request(port, MOTOR_SWITCH, motor_on_data, motor_on_request(port));
    stage_motor_request(port, MOTOR_SWITCH, motor_off_data, motor_off_request(port));
    return PAK_OK;
}
