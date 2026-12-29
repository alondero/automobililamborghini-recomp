#include "thread.h"

/* Interrupts of the disk drive add-on during a transfer.
 *   handle_disk_interrupt  runtime 0x80084690  handles one interrupt
 *   stop_disk_transfer  runtime 0x80084D34  stops the transfer
 *   post_disk_transfer_end  runtime 0x80084E1C  tells the waiting thread
 * The drive's buffer holds one sector, so a block moves in 85 steps: the drive
 * interrupts, one sector is copied, and the drive goes on. When reading, the
 * drive's four error-correction sectors follow. No code that was found installs
 * the handler, and the game has no use for a disk drive.
 * Evidence: docs/system-library-source.md. */

typedef struct {
    s32 result;                 /* 00 see below */
    u32 ram;                    /* 04 next sector goes here or comes from here */
    u32 *correction;            /* 08 target of the error-correction sectors */
    u32 sector_size;            /* 0C bytes */
    u32 bad_sectors;            /* 10 */
    s32 bad_sector[4];          /* 14 their numbers, from 1 */
} DiskBlock;

typedef struct {
    s32 command;                /* 00 */
    u16 mode;                   /* 04 */
    u16 block;                  /* 06 block in progress, 0 or 1 */
    s32 sector;                 /* 08 sectors done */
    u32 unknown_0C;
    u32 control;                /* 10 value for DISK_CONTROL without a request */
    u32 unknown_14;
    DiskBlock blocks[2];        /* 18 */
} DiskTransfer;

typedef struct {
    u32 unknown_00[5];
    DiskTransfer transfer;
} DiskDrive;
_Static_assert(sizeof(DiskBlock) == 0x24 && __builtin_offsetof(DiskTransfer, blocks) == 0x18, "disk layout");

enum { COMMAND_READ = 0, COMMAND_WRITE = 1, COMMAND_FINISHED = 2 };
/* Modes 1 and 2 move one or two whole blocks. Mode 3 rereads into the same
 * sector buffer, only to find bad sectors. */
enum { MODE_TWO_BLOCKS = 2, MODE_TEST = 3 };
enum { SECTORS = 85, CORRECTION_SECTORS = 4, SECTORS_WITH_CORRECTION = SECTORS + 2, NOT_STARTED = -1 };
enum {
    RESULT_DONE = 0, RESULT_BAD_COMMAND = 4, RESULT_NOT_FINISHED = 22, RESULT_BAD_SECTORS = 23,
    RESULT_WRONG_SECTOR = 24, RESULT_BUS_BUSY = 29
};
enum { NOT_FOR_US = 0, HANDLED = 1 };

#define disk_drive (*(DiskDrive **)0x8011ca44u)

#define PI_STATUS (*(volatile u32 *)0xa4600010u)
enum { PI_TRANSFER_BUSY = 1, PI_BUSY = 3, PI_CLEAR_INTERRUPT = 2 };

#define DISK_STATUS (*(volatile u32 *)0xa5000508u)
#define STATUS_DATA 0x40000000u                 /* a sector is ready, or wanted */
#define STATUS_CORRECTION 0x10000000u           /* the correction sectors are ready */
#define STATUS_DRIVE_INTERRUPT 0x08000000u      /* the drive itself, not the transfer */
#define STATUS_RESET_INTERRUPT 0x02000000u
#define DISK_CONTROL (*(volatile u32 *)0xa5000510u)
#define CONTROL_RESET 0x10000000u
#define CONTROL_END_RESET_INTERRUPT 0x01000000u
#define DISK_ERROR_CHECKED 0x00200000u          /* the same address when read */
#define DISK_ERROR_SECTOR 0x00400000u
#define DISK_ERROR_TIMING 0x02000000u

#define SECTOR_BUFFER 0x05000400u
#define CORRECTION_BUFFER 0x05000000u
enum { TO_RAM = 0, TO_DISK = 1 };

#define LINE_CARTRIDGE 0x00000800u              /* in allowed_interrupts */
#define TRANSFER_INTERRUPTS 0x00100401u         /* parallel interface, RCP line, enable */
enum { EVENT_TRANSFER = 8 };

void start_device_transfer(DiskDrive *drive, s32 direction, u32 device, u32 ram, u32 size); /* starts a copy */
void stop_disk_transfer(void);
void post_disk_transfer_end(void);

static inline void wait_for_bus(void) {
    while (PI_STATUS & PI_BUSY) {}
}

/* The transfer had the parallel interface to itself; give it back to the others. */
static inline void release_bus(void) {
    PI_STATUS = PI_CLEAR_INTERRUPT;
    allowed_interrupts |= TRANSFER_INTERRUPTS;
}

static s32 fail(DiskBlock *block, s32 result) {
    block->result = result;
    stop_disk_transfer();
    return HANDLED;
}

static s32 write_next_sector(DiskTransfer *transfer, DiskBlock *block, u32 status) {
    if (!(status & STATUS_DATA)) {
        if (transfer->sector + 1 != transfer->mode * SECTORS) return fail(block, RESULT_WRONG_SECTOR);
        release_bus();
        block->result = RESULT_DONE;
        post_disk_transfer_end();
        return HANDLED;
    }
    block->ram += block->sector_size;
    ++transfer->sector;
    start_device_transfer(disk_drive, TO_DISK, SECTOR_BUFFER, block->ram, block->sector_size);
    return HANDLED;
}

static s32 read_next_sector(DiskTransfer *transfer, DiskBlock *block, u32 status) {
    if (transfer->mode == MODE_TEST) {
        if ((s32)(block->bad_sectors + 17) < transfer->sector) return fail(block, RESULT_DONE);
        if (!(status & STATUS_DATA)) return fail(block, RESULT_BAD_SECTORS);
    } else {
        block->ram += block->sector_size;
    }

    /* Four bad sectors can be corrected. */
    u32 error = DISK_CONTROL;
    if (((error & DISK_ERROR_CHECKED) && (error & DISK_ERROR_SECTOR)) || (error & DISK_ERROR_TIMING)) {
        if (block->bad_sectors < CORRECTION_SECTORS)
            block->bad_sector[block->bad_sectors] = transfer->sector + 1;
        else if (transfer->mode != MODE_TEST || transfer->sector >= SECTORS - 2)
            return fail(block, RESULT_BAD_SECTORS);
        ++block->bad_sectors;
    }

    if (status & STATUS_CORRECTION) {
        /* The original goes on after this failure, and the result is replaced. */
        if (transfer->sector != SECTORS_WITH_CORRECTION) fail(block, RESULT_WRONG_SECTOR);
        if (transfer->mode == MODE_TWO_BLOCKS && transfer->block == 0) {
            /* The second block follows at once. Its first sector adds one size. */
            transfer->block = 1;
            transfer->sector = NOT_STARTED;
            transfer->blocks[1].ram -= transfer->blocks[1].sector_size;
            block->result = RESULT_NOT_FINISHED;
        } else {
            release_bus();
            transfer->command = COMMAND_FINISHED;
            block->result = RESULT_DONE;
        }
        start_device_transfer(disk_drive, TO_RAM, CORRECTION_BUFFER, (u32)block->correction,
                      block->sector_size * CORRECTION_SECTORS);
        return HANDLED;
    }

    if (transfer->sector == NOT_STARTED && transfer->mode == MODE_TWO_BLOCKS && transfer->block == 1) {
        /* The first block's correction sectors have now arrived. For a block
         * without bad sectors the first four words must be 0. */
        DiskBlock *first = &transfer->blocks[0];
        if (first->bad_sectors == 0) {
            const u32 *check = first->correction;
            if ((check[0] | check[1] | check[2] | check[3]) != 0) return fail(first, RESULT_WRONG_SECTOR);
        }
        first->result = RESULT_DONE;
        post_disk_transfer_end();
    }

    ++transfer->sector;
    if (!(status & STATUS_DATA)) {
        if (transfer->sector < SECTORS) return fail(block, RESULT_WRONG_SECTOR);
        return HANDLED;
    }
    if (transfer->sector >= SECTORS) return fail(block, RESULT_WRONG_SECTOR);
    start_device_transfer(disk_drive, TO_RAM, SECTOR_BUFFER, block->ram, block->sector_size);
    block->result = RESULT_DONE;
    return HANDLED;
}

s32 handle_disk_interrupt(void) {
    DiskTransfer *transfer = &disk_drive->transfer;
    DiskBlock *block = &transfer->blocks[transfer->block];

    if (PI_STATUS & PI_TRANSFER_BUSY) {
        allowed_interrupts &= ~LINE_CARTRIDGE;
        block->result = RESULT_BUS_BUSY;
        post_disk_transfer_end();
        return HANDLED;
    }
    wait_for_bus();
    u32 status = DISK_STATUS;
    if (status & STATUS_RESET_INTERRUPT) {
        wait_for_bus();
        DISK_CONTROL = transfer->control | CONTROL_END_RESET_INTERRUPT;
        block->result = RESULT_DONE;
        return NOT_FOR_US;
    }
    if (transfer->command == COMMAND_FINISHED) return HANDLED;
    if (status & STATUS_DRIVE_INTERRUPT) {
        wait_for_bus();
        (void)DISK_STATUS;                      /* the value is not used */
        block->result = RESULT_NOT_FINISHED;
        post_disk_transfer_end();
        release_bus();
        return HANDLED;
    }
    switch (transfer->command) {
    case COMMAND_WRITE: return write_next_sector(transfer, block, status);
    case COMMAND_READ: return read_next_sector(transfer, block, status);
    default: return fail(block, RESULT_BAD_COMMAND);
    }
}

void stop_disk_transfer(void) {
    DiskTransfer *transfer = &disk_drive->transfer;
    wait_for_bus();
    DISK_CONTROL = transfer->control | CONTROL_RESET;
    wait_for_bus();
    DISK_CONTROL = transfer->control;
    post_disk_transfer_end();
    release_bus();
}

/* Posts the event that ends a normal ROM transfer. A full queue loses it. */
void post_disk_transfer_end(void) {
    Event *event = &events[EVENT_TRANSFER];
    MessageQueue *queue = event->queue;
    if (queue == 0 || queue->count >= queue->capacity) return;
    queue->messages[(queue->first + queue->count) % queue->capacity] = event->message;
    ++queue->count;
    if (queue->receivers->next != 0) add_thread_to_list(&ready_threads, take_first_thread(&queue->receivers));
}
