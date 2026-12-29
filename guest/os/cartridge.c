#include "device_io.h"

/* The cartridge bus: reads and writes between cartridge and RAM.
 *   osPiStartDma    runtime 0x80075180  sends a request to the cartridge thread
 *   cartridge_thread   runtime 0x8007DC80  that thread
 *   start_rom_transfer, start_device_transfer        runtime 0x8007D970  start one transfer
 *   describe_rom, describe_disk_drive        runtime 0x8007D6A0  describe the devices
 *   take_cartridge_bus, give_back_cartridge_bus        runtime 0x8007D8E0  take and give back the bus
 *   read_rom_word, write_device_word, read_device_word   single words
 *   block_interrupt_sources, allow_interrupt_sources        block and allow interrupt sources
 *   send_urgent_message   runtime 0x8007EEA0  puts a message in front of the others
 *   cartridge_request_queue   runtime 0x8007EFF0  the cartridge thread's queue
 *   let_other_threads_run   runtime 0x800854C0  lets other threads run
 * Evidence: docs/system-library-source.md. The host reads the ROM itself, so the
 * game does not use this copy. guest/device_managers.c starts the thread. */

#define PI_RAM_ADDRESS REGISTER(0xa4600000u)
#define PI_CARTRIDGE_ADDRESS REGISTER(0xa4600004u)
#define PI_STORE_LENGTH REGISTER(0xa4600008u)   /* RAM to cartridge; the write starts it */
#define PI_LOAD_LENGTH REGISTER(0xa460000cu)    /* cartridge to RAM */
#define PI_STATUS REGISTER(0xa4600010u)
enum { PI_BUSY = 3, PI_CLEAR_INTERRUPT = 2 };
/* Bus timing, one set for each of the two address ranges. */
#define PI_LATENCY(domain) REGISTER(0xa4600014u + (domain) * 0x10u)
#define PI_PULSE(domain) REGISTER(0xa4600018u + (domain) * 0x10u)
#define PI_PAGE(domain) REGISTER(0xa460001cu + (domain) * 0x10u)
#define PI_RELEASE(domain) REGISTER(0xa4600020u + (domain) * 0x10u)

#define rom_base (*(const u32 *)0x80000308u)    /* left by the console's boot code */
#define ROM_BUS_ADDRESS 0xb0000000u
#define DISK_BUS_ADDRESS 0xa5000000u

/* A transfer of the disk drive add-on; guest/os/disk_interrupt.c does the work. */
typedef struct {
    s32 result;
    u32 ram;
    u32 correction;
    u32 sector_size;
    u32 unknown_10[5];
} DiskBlock;
typedef struct {
    u32 command;
    u16 mode;
    u16 block;                  /* in progress, 0 or 1 */
    s32 sector;
    u32 unknown_0C;
    u32 control;                /* 10 value for DISK_CONTROL without a request */
    u32 unknown_14;
    DiskBlock blocks[2];        /* 18 */
} DiskTransfer;
_Static_assert(sizeof(DiskTransfer) == 0x60, "disk layout");
enum { COMMAND_READ = 0, COMMAND_WRITE = 1 };
enum { MODE_TWO_BLOCKS = 2, MODE_TEST = 3 };
enum { RESULT_DONE = 0, RESULT_BAD_COMMAND = 4, RESULT_BUS_BUSY = 29 };
#define DISK_STATUS 0x05000508u
#define DISK_CONTROL 0x05000510u
enum { DISK_START = 0x80000000, DISK_RESET = 0x10000000, DISK_CLEAR_INTERRUPT = 0x01000000 };
#define DISK_RESET_INTERRUPT 0x02000000u

typedef struct Device {
    struct Device *next;
    u8 type;
    u8 latency, page, release, pulse;
    u8 domain;
    u32 base;                   /* 0C bus address */
    u32 unknown_10;
    DiskTransfer transfer;      /* 14 */
} Device;
_Static_assert(sizeof(Device) == 0x74, "device layout");
enum { DEVICE_ROM = 0, DEVICE_DISK = 2 };
#define rom_device ((Device *)0x8011c950u)
#define disk_device ((Device *)0x8011c9d0u)
#define disk_drive (*(Device **)0x8011ca44u)    /* for the drive's interrupt handler */
#define devices (*(Device **)0x8008d0bcu)       /* newest first */
#define device_timing ((Device **)0x8008d0c0u)  /* whose timing each range has */

enum {
    REQUEST_REPLY = 10, REQUEST_LOAD = 11, REQUEST_STORE = 12,
    REQUEST_DEVICE_LOAD = 15, REQUEST_DEVICE_STORE = 16,
};
typedef struct {
    u16 kind;
    u8 priority;
    MessageQueue *reply_queue;
    u32 ram;                    /* 08 */
    u32 offset;                 /* 0C on the device */
    u32 size;                   /* 10 */
    Device *device;             /* 14 0 for a plain ROM request */
} Request;

enum { TO_RAM = 0, TO_DEVICE = 1 };
typedef struct {
    u32 started;
    Thread *thread;
    MessageQueue *commands, *events_done, *bus_free;
    s32 (*start)(s32 direction, u32 offset, u32 ram, u32 size);
    s32 (*start_device)(Device *device, s32 direction, u32 offset, u32 ram, u32 size);
} Manager;
#define manager (*(Manager *)0x8008d0a0u)
#define bus_queue_ready (*(u32 *)0x8008d1d0u)
#define bus_free_queue ((MessageQueue *)0x8011ca58u)
enum { PRIORITY_URGENT = 1 };

#define CARTRIDGE_INTERRUPT_BLOCK 0x00100401u
#define CARTRIDGE_INTERRUPT_ALLOW 0x00100c01u
#define KEEP_ALLOWED 0x00000401u

void create_cartridge_bus_queue(void);                       /* creates the bus queue */
s32 read_rom_word(u32 offset, u32 *value);
s32 send_urgent_message(MessageQueue *queue, u32 message, s32 wait);
MessageQueue *cartridge_request_queue(void);
void block_interrupt_sources(u32 sources);
void allow_interrupt_sources(u32 sources);
s32 write_device_word(Device *device, u32 offset, u32 value);
s32 read_device_word(Device *device, u32 offset, u32 *value);
void let_other_threads_run(void);

static inline void wait_for_bus(void) {
    while (PI_STATUS & PI_BUSY) {}
}

s32 read_rom_word(u32 offset, u32 *value) {
    wait_for_bus();
    *value = UNCACHED(rom_base | offset);
    return DONE;
}

static inline void add_device(Device *device) {
    const u32 enable = disable_interrupts();
    device->next = devices;
    devices = device;
    if (device == disk_device) disk_drive = device;
    restore_interrupts(enable);
}

/* The game's ROM. Its first word holds the timing it needs. */
Device *describe_rom(void) {
    Device *const device = rom_device;
    u32 timing = 0;
    if (device->base == ROM_BUS_ADDRESS) return device;
    device->type = DEVICE_ROM;
    device->base = ROM_BUS_ADDRESS;
    read_rom_word(0, &timing);
    device->latency = (u8)timing;
    device->pulse = (u8)(timing >> 8);
    device->page = (timing >> 16) & 0xf;
    device->release = (timing >> 20) & 0xf;
    device->domain = 0;
    clear_memory(&device->transfer, sizeof(DiskTransfer));
    add_device(device);
    return device;
}

/* The disk drive. Unlike the ROM it is added again by every call, which makes
 * the list of devices a ring. */
Device *describe_disk_drive(void) {
    Device *const device = disk_device;
    device->type = DEVICE_DISK;
    device->base = DISK_BUS_ADDRESS;
    device->latency = 3;
    device->pulse = 6;
    device->page = 6;
    device->release = 2;
    device->domain = 1;
    PI_LATENCY(1) = 3;
    PI_PULSE(1) = device->pulse;
    PI_PAGE(1) = device->page;
    PI_RELEASE(1) = device->release;
    clear_memory(&device->transfer, sizeof(DiskTransfer));
    add_device(device);
    return device;
}

/* `priority` 1 goes before the waiting requests. Returns -1 when the thread has
 * not been started or its queue is full. */
s32 osPiStartDma(Request *request, s32 priority, s32 direction, u32 offset, u32 ram, u32 size, MessageQueue *reply_queue) {
    if (!manager.started) return BUSY;
    request->kind = direction == TO_RAM ? REQUEST_LOAD : REQUEST_STORE;
    request->priority = (u8)priority;
    request->reply_queue = reply_queue;
    request->ram = ram;
    request->offset = offset;
    request->size = size;
    request->device = 0;
    if (priority == PRIORITY_URGENT) return send_urgent_message(cartridge_request_queue(), (u32)request, NO_WAIT);
    return osSendMesg(cartridge_request_queue(), (u32)request, NO_WAIT);
}

MessageQueue *cartridge_request_queue(void) {
    return manager.started ? manager.commands : 0;
}

/* osSendMesg, but the message becomes the next one to be received. */
s32 send_urgent_message(MessageQueue *queue, u32 message, s32 wait) {
    const u32 enable = disable_interrupts();
    while (queue->count >= queue->capacity) {
        if (wait != WAIT) {
            restore_interrupts(enable);
            return BUSY;
        }
        running_thread->state = THREAD_WAITING;
        give_up_processor(&queue->senders);
    }
    queue->first = (queue->first + queue->capacity - 1) % queue->capacity;
    queue->messages[queue->first] = message;
    ++queue->count;
    if (queue->receivers->next) osStartThread(take_first_thread(&queue->receivers));
    restore_interrupts(enable);
    return DONE;
}

void take_cartridge_bus(void) {
    u32 message;
    if (!bus_queue_ready) create_cartridge_bus_queue();
    osRecvMesg(bus_free_queue, &message, WAIT);
}

void give_back_cartridge_bus(void) {
    osSendMesg(bus_free_queue, 0, NO_WAIT);
}

static inline s32 start_transfer(s32 direction, u32 size) {
    if (direction == TO_RAM) PI_LOAD_LENGTH = size - 1;
    else if (direction == TO_DEVICE) PI_STORE_LENGTH = size - 1;
    else return -1;
    return DONE;
}

s32 start_rom_transfer(s32 direction, u32 offset, u32 ram, u32 size) {
    wait_for_bus();
    PI_RAM_ADDRESS = physical_address_of(ram);
    PI_CARTRIDGE_ADDRESS = (rom_base | offset) & PHYSICAL_MASK;
    return start_transfer(direction, size);
}

/* Writes the timing values that differ from the range's last device. */
static inline void use_timing(const Device *device, u32 domain) {
    const Device *const last = device_timing[domain];
    if (last->latency != device->latency) PI_LATENCY(domain) = device->latency;
    if (last->page != device->page) PI_PAGE(domain) = device->page;
    if (last->release != device->release) PI_RELEASE(domain) = device->release;
    if (last->pulse != device->pulse) PI_PULSE(domain) = device->pulse;
}

s32 start_device_transfer(Device *device, s32 direction, u32 offset, u32 ram, u32 size) {
    wait_for_bus();
    const u32 domain = device->domain;
    if (device_timing[domain] != device) {
        use_timing(device, domain == 0 ? 0 : 1);
        device_timing[domain] = device;
    }
    PI_RAM_ADDRESS = physical_address_of(ram);
    PI_CARTRIDGE_ADDRESS = (device->base | offset) & PHYSICAL_MASK;
    return start_transfer(direction, size);
}

s32 write_device_word(Device *device, u32 offset, u32 value) {
    wait_for_bus();
    UNCACHED(device->base | offset) = value;
    return DONE;
}

s32 read_device_word(Device *device, u32 offset, u32 *value) {
    wait_for_bus();
    *value = UNCACHED(device->base | offset);
    return DONE;
}

/* The change reaches the processor when a thread is next switched to. */
void block_interrupt_sources(u32 sources) {
    const u32 enable = disable_interrupts();
    allowed_interrupts &= ~(sources & ~KEEP_ALLOWED);
    restore_interrupts(enable);
}

void allow_interrupt_sources(u32 sources) {
    const u32 enable = disable_interrupts();
    allowed_interrupts |= sources;
    restore_interrupts(enable);
}

/* The running thread waits as a ready one, so the switch applies the new mask. */
void let_other_threads_run(void) {
    const u32 enable = disable_interrupts();
    running_thread->state = THREAD_READY;
    give_up_processor(&ready_threads);
    restore_interrupts(enable);
}

/* Lets the drive's interrupt handler do a transfer, and answers when it ends. */
static inline void run_disk_transfer(Manager *own, Request *request) {
    u32 ignored, status;
    DiskTransfer *transfer = &request->device->transfer;
    DiskBlock *block = &transfer->blocks[transfer->block];
    transfer->sector = -1;
    /* The handler adds a sector before it moves one. */
    if (transfer->mode != MODE_TEST) block->ram -= block->sector_size;
    s32 answer_twice = transfer->mode == MODE_TWO_BLOCKS && request->device->transfer.command == COMMAND_READ;

    osRecvMesg(own->bus_free, &ignored, WAIT);
    block_interrupt_sources(CARTRIDGE_INTERRUPT_BLOCK);
    write_device_word(request->device, DISK_CONTROL, transfer->control | DISK_START);
    for (;;) {
        osRecvMesg(own->events_done, &ignored, WAIT);
        transfer = &request->device->transfer;
        block = &transfer->blocks[transfer->block];
        if (block->result == RESULT_BUS_BUSY) {
            write_device_word(request->device, DISK_CONTROL, transfer->control | DISK_RESET);
            write_device_word(request->device, DISK_CONTROL, transfer->control);
            read_device_word(request->device, DISK_STATUS, &status);
            if (status & DISK_RESET_INTERRUPT)
                write_device_word(request->device, DISK_CONTROL, transfer->control | DISK_CLEAR_INTERRUPT);
            block->result = RESULT_BAD_COMMAND;
            PI_STATUS = PI_CLEAR_INTERRUPT;
            allow_interrupt_sources(CARTRIDGE_INTERRUPT_ALLOW);
        }
        osSendMesg(request->reply_queue, (u32)request, NO_WAIT);
        /* The first of two blocks is reported as soon as it has been read. */
        if (!answer_twice || request->device->transfer.blocks[0].result != RESULT_DONE) break;
        answer_twice = 0;
    }
    osSendMesg(own->bus_free, 0, NO_WAIT);
    if (request->device->transfer.block == 1) let_other_threads_run();
}

/* Returns 0 when a transfer has been started. */
static inline s32 start_request(Manager *own, Request *request) {
    u32 ignored;
    switch (request->kind) {
    case REQUEST_LOAD:
        osRecvMesg(own->bus_free, &ignored, WAIT);
        return own->start(TO_RAM, request->offset, request->ram, request->size);
    case REQUEST_STORE:
        osRecvMesg(own->bus_free, &ignored, WAIT);
        return own->start(TO_DEVICE, request->offset, request->ram, request->size);
    case REQUEST_DEVICE_LOAD:
        osRecvMesg(own->bus_free, &ignored, WAIT);
        return own->start_device(request->device, TO_RAM, request->offset, request->ram, request->size);
    case REQUEST_DEVICE_STORE:
        osRecvMesg(own->bus_free, &ignored, WAIT);
        return own->start_device(request->device, TO_DEVICE, request->offset, request->ram, request->size);
    case REQUEST_REPLY:
        osSendMesg(request->reply_queue, (u32)request, NO_WAIT);
        return -1;
    default:
        return -1;
    }
}

/* The cartridge thread. It never returns. */
void cartridge_thread(Manager *own) {
    for (;;) {
        Request *request;
        u32 ignored;
        osRecvMesg(own->commands, (u32 *)&request, WAIT);
        const Device *const device = request->device;
        if (device && device->type == DEVICE_DISK &&
            (device->transfer.command == COMMAND_READ || device->transfer.command == COMMAND_WRITE)) {
            run_disk_transfer(own, request);
        } else if (start_request(own, request) == DONE) {
            osRecvMesg(own->events_done, &ignored, WAIT);
            osSendMesg(request->reply_queue, (u32)request, NO_WAIT);
            osSendMesg(own->bus_free, 0, NO_WAIT);
        }
        /* A transfer that cannot start keeps the bus: the message that frees it
         * is never sent back. */
    }
}
