#include "race_world.h"

/* Recovered USA serial port driver: the lock around serial transfers, the
 * power-on query of the four ports and the query for an accessory in a pad.
 * Runtime 0x80079570..0x80079C9C, 0x8007EAC0..0x8007EB80 and
 * 0x80082500..0x8008260C. The transfer itself, start_serial_transfer, is a host
 * function in the port. Evidence: docs/device-code-source.md. */

#define SERIAL __attribute__((noinline, section(".recomp_patch")))
/* The original reads some locals that nothing has set. The compiler must take
 * their contents as they are. */
#define LEFT_UNSET(object) __asm__("" : "=m"(object))

#define PORTS 4
#define WAIT 1
#define NO_WAIT 0

#define ports_started S32_AT(0x8008d110u)
#define clock_rate (*(const u64 *)0x8008d080u)  /* counts per second */
/* What the accessory transfer buffer was last used for. */
enum { REQUEST_STATUS = 0 };

/* A transfer buffer is 64 bytes: the requests, and in its last word 1 when the
 * interface is to carry them out. The answers replace the requests. */
#define BUFFER_WORDS 16
#define RUN_REQUESTS 1
#define END_OF_REQUESTS 0xfe
#define FILLER 0xff
#define PAD_BUFFER 0x8011c640u
#define ACCESSORY_BUFFER 0x8011c6d0u
enum { FETCH_ANSWERS = 0, SEND_REQUESTS = 1 };

#define lock_ready S32_AT(0x8008d200u)
#define LOCK_QUEUE 0x8011dcd8u
#define LOCK_MESSAGES 0x8011dcd0u
#define TIMER_QUEUE 0x8011c6a8u
#define TIMER_MESSAGES 0x8011c6c0u

/* Request 0 asks a port what is connected. */
typedef struct {
    u8 filler, send_size, answer_size, command;
    u8 type_low, type_high, status, filler_end;
} StatusRequest;
_Static_assert(sizeof(StatusRequest) == 8, "StatusRequest");

typedef struct {
    u16 type;
    u8 status;
    u8 error;           /* 8: nothing answered, 4: transfer failed */
} PortStatus;
enum { ACCESSORY_PRESENT = 1, ACCESSORY_CHANGED = 2, ADDRESS_ERROR = 4 };
/* The interface puts its errors above the answer size. */
#define ANSWER_ERROR(size) (((size) & 0xc0) >> 4)

enum { ACCESSORY_OK = 0, NO_ACCESSORY = 1, NEW_ACCESSORY = 2, NO_CONTACT = 4 };

typedef struct { u32 unknown[6]; } MessageQueue;
typedef struct { u32 unknown[8]; } Timer;

s32 osSetTimer_recomp(Timer *timer, u64 delay, u64 interval, MessageQueue *queue, u32 *message);
void osCreateMesgQueue_recomp(void *queue, void *messages, s32 count);
s32 osSendMesg_recomp(void *queue, u32 message, s32 wait);
s32 osRecvMesg_recomp(void *queue, u32 *message, s32 wait);

u64 read_clock(void);                        /* counts since power-on */
u64 product_64(u64 left, u64 right);         /* product */
u64 quotient_64(u64 dividend, u64 divisor);   /* quotient */
s32 start_serial_transfer(s32 direction, u32 buffer);   /* starts one transfer */

/* Makes the lock: a queue that holds one message while nobody uses the port. */
SERIAL void create_serial_lock(void) {
    lock_ready = 1;
    osCreateMesgQueue_recomp((void *)LOCK_QUEUE, (void *)LOCK_MESSAGES, 1);
    osSendMesg_recomp((void *)LOCK_QUEUE, 0, NO_WAIT);
}

/* Takes the lock. */
SERIAL void take_serial_lock(void) {
    u32 message;
    if (lock_ready == 0) create_serial_lock();
    osRecvMesg_recomp((void *)LOCK_QUEUE, &message, WAIT);
}

/* Gives it back. */
SERIAL void release_serial_lock(void) {
    osSendMesg_recomp((void *)LOCK_QUEUE, 0, NO_WAIT);
}

static void stage_status_requests(u32 buffer, s32 command) {
    static const StatusRequest blank = {FILLER, 1, 3, 0, FILLER, FILLER, FILLER, FILLER};
    u32 *const words = (u32 *)buffer;
    StatusRequest *request = (StatusRequest *)buffer;
    for (s32 i = 0; i < BUFFER_WORDS; ++i) words[i] = 0;
    words[BUFFER_WORDS - 1] = RUN_REQUESTS;
    for (s32 port = 0; port < pad_port_count; ++port, ++request) {
        *request = blank;
        request->command = (u8)command;
    }
    *(u8 *)request = END_OF_REQUESTS;
}

/* Sets one bit for each port that answered. A port that did not keeps its old
 * type and status. */
static void read_status_answers(u32 buffer, u8 *connected, PortStatus *ports) {
    const StatusRequest *answer = (const StatusRequest *)buffer;
    u8 answered = 0;
    for (s32 port = 0; port < pad_port_count; ++port, ++answer, ++ports) {
        ports->error = ANSWER_ERROR(answer->answer_size);
        if (ports->error != 0) continue;
        ports->type = (u16)(answer->type_high << 8 | answer->type_low);
        ports->status = answer->status;
        answered |= (u8)(1 << port);
    }
    *connected = answered;
}

/* The power-on query. */
SERIAL void pack_first_port_requests(s32 command) {
    stage_status_requests(PAD_BUFFER, command);
}
SERIAL void read_first_port_answers(u8 *connected, PortStatus *ports) {
    read_status_answers(PAD_BUFFER, connected, ports);
}

/* The accessory query. */
SERIAL void pack_accessory_requests(s32 command) {
    last_request = (u8)command;
    stage_status_requests(ACCESSORY_BUFFER, command);
}
SERIAL void read_accessory_answers(u8 *connected, PortStatus *ports) {
    read_status_answers(ACCESSORY_BUFFER, connected, ports);
}

/* Both halves of a transfer; the end of each arrives as a message. */
static s32 exchange(void *queue, u32 buffer) {
    u32 message;
    start_serial_transfer(SEND_REQUESTS, buffer);
    osRecvMesg_recomp(queue, &message, WAIT);
    const s32 result = start_serial_transfer(FETCH_ANSWERS, buffer);
    osRecvMesg_recomp(queue, &message, WAIT);
    return result;
}

/* Half a second after power-on in clock counts. */
static u64 pads_ready_time(void) {
    return quotient_64(product_64(500000, clock_rate), 1000000);
}

/* Starts the ports once: waits until the pads can answer, then asks what is
 * connected. */
SERIAL s32 start_serial_ports(void *queue, u8 *connected, PortStatus *ports) {
    if (ports_started != 0) return 0;
    ports_started = 1;

    const u64 now = read_clock();
    if (now < pads_ready_time()) {
        MessageQueue wake_queue;
        Timer timer;
        u32 message;
        osCreateMesgQueue_recomp(&wake_queue, &message, 1);
        osSetTimer_recomp(&timer, pads_ready_time() - now, 0, &wake_queue, &message);
        osRecvMesg_recomp(&wake_queue, &message, WAIT);
    }

    pad_port_count = PORTS;
    pack_first_port_requests(REQUEST_STATUS);
    const s32 result = exchange(queue, PAD_BUFFER);
    read_first_port_answers(connected, ports);
    last_request = REQUEST_STATUS;
    create_serial_lock();
    osCreateMesgQueue_recomp((void *)TIMER_QUEUE, (void *)TIMER_MESSAGES, 1);
    return result;
}

/* Finds the ports with an accessory, one bit each. Up to three queries: it
 * asks again until every port reports an address error, so the usual pads are
 * asked three times. The answers to the last query count. */
SERIAL s32 find_port_accessories(void *queue, u8 *accessories) {
    PortStatus ports[PORTS];
    u8 connected, found = 0;
    s32 result, port, tries = 3;
    LEFT_UNSET(ports);

    take_serial_lock();
    do {
        pack_accessory_requests(REQUEST_STATUS);
        result = exchange(queue, ACCESSORY_BUFFER);
        read_accessory_answers(&connected, ports);
        for (port = 0; port < pad_port_count; ++port) {
            if (ports[port].status & ADDRESS_ERROR) continue;
            --tries;
            break;
        }
        if (port == pad_port_count) tries = 0;
    } while (tries > 0);

    for (port = 0; port < pad_port_count; ++port)
        if (ports[port].error == 0 && (ports[port].status & ACCESSORY_PRESENT)) found |= (u8)(1 << port);
    release_serial_lock();
    *accessories = found;
    return result;
}

/* Asks one port for its accessory. The caller holds the lock. The status comes
 * before the error, so a silent port is judged by unset bits first. */
SERIAL s32 port_accessory_status(void *queue, s32 port) {
    PortStatus ports[PORTS];
    u8 connected;
    LEFT_UNSET(ports);

    pack_accessory_requests(REQUEST_STATUS);
    const s32 result = exchange(queue, ACCESSORY_BUFFER);
    read_accessory_answers(&connected, ports);

    const PortStatus *const asked = &ports[port];
    if ((asked->status & ACCESSORY_PRESENT) && (asked->status & ACCESSORY_CHANGED)) return NEW_ACCESSORY;
    if (asked->error != 0 || !(asked->status & ACCESSORY_PRESENT)) return NO_ACCESSORY;
    if (asked->status & ADDRESS_ERROR) return NO_CONTACT;
    return result;
}
