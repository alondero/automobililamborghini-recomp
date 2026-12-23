// USA task scheduler parity against its generated ROM oracle. The scheduler
// thread never ends, so a stand-in leaves it after a number of messages.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_80074380);
PARITY_BODY(func_800743D0);
PARITY_BODY(func_80074470);
PARITY_BODY(func_80074654);
PARITY_BODY(func_80074704);
PARITY_BODY(func_80074884);
PARITY_BODY(func_80074AB0);
PARITY_BODY(func_80074AB8);
PARITY_BODY(func_80074B40);
PARITY_BODY(func_80074B90);

constexpr uint32_t kScheduler = 0x80098f08u, kEvents = kScheduler + 0x40, kArrivals = kScheduler + 0x78;
constexpr uint32_t kClients = kScheduler + 0x260, kAudio = kScheduler + 0x264, kGraphics = kScheduler + 0x268;
constexpr uint32_t kRspTask = kScheduler + 0x274, kRdpTask = kScheduler + 0x278, kWaiting = kScheduler + 0x280;
constexpr uint32_t kPool = 0x80300000u, kTaskSize = 0x60, kPoolSize = 64, kPicked = 0x80310000u;
constexpr uint32_t kClientPool = 0x80320000u;
constexpr int kMessages = 40;

// What the stand-ins choose; restarted for each body, so both meet the same machine.
static uint32_t seed = 1, first_arrival = 0, arrival = 0;
static Random machine{1};
static int messages = 0;
static bool stale_stack = false, stale_events = false;
static void* leave[5];

static uint32_t task(uint32_t index) { return kPool + index * kTaskSize; }
static uint32_t at(uint8_t* rdram, uint32_t a) { return static_cast<uint32_t>(get_word(rdram, a)); }

extern "C" {
void func_8007F200(uint8_t* rdram, recomp_context* ctx) {
    record("shown frame", rdram, {});
    ctx->r2 = address(0x8036a000u);
}
void func_8007F240(uint8_t* rdram, recomp_context* ctx) {
    record("next frame", rdram, {});
    ctx->r2 = address(machine.chance(80) ? 0x8036a000u : 0x803b5000u);
}
void func_8007F280(uint8_t* rdram, recomp_context* ctx) { record("show frame", rdram, {low(ctx->r4), at(rdram, 0x8008d0d8)}); }
void func_8007F2D0(uint8_t* rdram, recomp_context*) { record("write back cache", rdram, {}); }
void func_8007F5F0(uint8_t* rdram, recomp_context* ctx) {
    record("start RDP", rdram, {low(ctx->r4), low(ctx->r6), low(ctx->r7), at(rdram, 0x8008d0d0), at(rdram, 0x8008d0d4)});
    ctx->r2 = address(reply(2) ? 0u : 0xffffffffu);
}
void func_80073DD0(uint8_t* rdram, recomp_context* ctx) { record("black", rdram, {low(ctx->r4), at(rdram, 0x8008d0d8)}); }
void func_80075C60(uint8_t* rdram, recomp_context* ctx) { record("video mode", rdram, {low(ctx->r4)}); }
void func_8007ED10(uint8_t* rdram, recomp_context* ctx) { record("video thread", rdram, {low(ctx->r4)}); }

static void receive(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t queue = low(ctx->r4), target = low(ctx->r5);
    record("receive", rdram, {queue, low(ctx->r6)});
    ctx->r2 = address(0xffffffffu);
    if (queue == kArrivals) {
        if (arrival == kPoolSize || !machine.chance(55)) return;
        word(rdram, target, task(arrival++));
    } else {
        if (++messages > kMessages) __builtin_longjmp(leave, 1);
        // A save state can replace the thread's stack while it waits.
        if (stale_stack)
            for (uint32_t a = low(ctx->r29); a < kGuestStack; a += 4) word(rdram, a, 0xa5a50000u ^ a);
        // A processor reports only while it has a task; the original relies on it.
        std::vector<uint32_t> events{0x29a, 0x29a, 0x29d, 0x299, 0x29e, 0};
        if (at(rdram, kRspTask)) events.insert(events.end(), 6, 0x29b);
        if (at(rdram, kRdpTask)) events.insert(events.end(), 6, 0x29c);
        if (stale_events) {
            if (!at(rdram, kRspTask)) events.insert(events.end(), 6, 0x29b);
            if (!at(rdram, kRdpTask)) events.insert(events.end(), 6, 0x29c);
        }
        word(rdram, target, events[machine.below(static_cast<unsigned>(events.size()))]);
    }
    ctx->r2 = 0;
}
static void send(uint8_t* rdram, recomp_context* ctx) {
    record("send", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), at(rdram, 0x8008d0d8)});
    ctx->r2 = address(reply(3) ? 0u : 0xffffffffu);
}
static void yielded(uint8_t* rdram, recomp_context* ctx) {
    record("yielded", rdram, {low(ctx->r4), at(rdram, low(ctx->r4) - 0xc)});
    ctx->r2 = machine.chance(65);
}
static void interrupts(uint8_t* rdram, recomp_context* ctx) {
    record("interrupt mask", rdram, {low(ctx->r4)});
    // Another thread may have changed the list just before the mask took effect.
    if (low(ctx->r4) == 1 && machine.chance(20)) word(rdram, kClients, kClientPool + machine.below(6) * 8);
    ctx->r2 = address(machine.next());
}

// The oracle calls the library's own names, the guest the register adapters.
#define RUNTIME(name, body) \
    void name(uint8_t* rdram, recomp_context* ctx) { body; } \
    void name##_recomp(uint8_t* rdram, recomp_context* ctx) { body; }
RUNTIME(osRecvMesg, receive(rdram, ctx))
RUNTIME(osSendMesg, send(rdram, ctx))
RUNTIME(osSpTaskYielded, yielded(rdram, ctx))
RUNTIME(osSetIntMask, interrupts(rdram, ctx))
RUNTIME(osSpTaskYield, (void)ctx; record("yield", rdram, {at(rdram, at(rdram, kRspTask) + 4)}))
RUNTIME(osSpTaskLoad, record("load", rdram, {low(ctx->r4), at(rdram, low(ctx->r4) - 0xc)}))
RUNTIME(osSpTaskStartGo, record("go", rdram, {low(ctx->r4)}))
RUNTIME(osCreateMesgQueue, record("create queue", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)}))
RUNTIME(osSetEventMesg, record("event", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)}))
RUNTIME(osViSetEvent, record("retrace event", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)}))
RUNTIME(osCreateThread, record("create thread", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7),
                                                        stacked(rdram, ctx, 0x10), stacked(rdram, ctx, 0x14)}))
RUNTIME(osStartThread, record("start thread", rdram, {low(ctx->r4)}))
#undef RUNTIME
}

// Restarts the machine, and puts arguments where three of the originals take
// them: `s0`, `s1`, `s3` and `s4`. Those must come back unchanged.
template <Body body, int first = 0, int second = 0, int third = 0>
__attribute__((noinline)) static void start(uint8_t* rdram, recomp_context* ctx) {
    machine = Random{seed};
    messages = 0;
    arrival = first_arrival;
    gpr* const saved[] = {&ctx->r16, &ctx->r17, &ctx->r18, &ctx->r19, &ctx->r20};
    if (first) *saved[first - 16] = ctx->r4;
    if (second) *saved[second - 16] = ctx->r5;
    if (third) *saved[third - 16] = ctx->r6;
    if (__builtin_setjmp(leave) == 0) body(rdram, ctx);
}
// The replacement with the stack of another build after every wait.
__attribute__((noinline)) static void start_stale(uint8_t* rdram, recomp_context* ctx) {
    stale_stack = true;
    start<func_80074884>(rdram, ctx);
    stale_stack = false;
}
#define COMPARE_STARTED(symbol, registers, ...) \
    parity::compare(#symbol, start<symbol REGISTERS_##registers>, start<symbol##_reference REGISTERS_##registers>, base, __VA_ARGS__)
#define REGISTERS_none
#define REGISTERS_s0 , 16
#define REGISTERS_s4 , 20
#define REGISTERS_s0_s1_s3 , 16, 17, 19

static uint32_t flags(Random& random) {
    uint32_t value = random.chance(85) ? random.pick({3, 3, 3, 2, 1, 6, 7}) : random.below(8);
    for (uint32_t bit : {0x10u, 0x20u, 0x40u}) if (random.chance(bit == 0x10 ? 30 : 70)) value |= bit;
    return value | (random.chance(10) ? 0x80u << random.below(24) : 0u);
}

static uint32_t chain(uint8_t* rdram, uint32_t& next, unsigned count, uint32_t last_at) {
    uint32_t first = 0, previous = 0;
    for (; count; --count) {
        const uint32_t one = task(next++);
        if (previous) word(rdram, previous, one);
        else first = one;
        previous = one;
    }
    if (previous) word(rdram, previous, 0);
    word(rdram, last_at, previous);
    return first;
}

static void scene(uint8_t* rdram, Random& random) {
    seed = random.next() | 1;
    for (uint32_t i = 0; i < 0x290; i += 4) word(rdram, kScheduler + i, random.next());
    for (uint32_t i = 0; i < kPoolSize; ++i) {
        for (uint32_t j = 0; j < kTaskSize; j += 4) word(rdram, task(i) + j, random.next());
        const uint32_t work = flags(random);
        word(rdram, task(i) + 4, random.below(4) | (random.chance(30) ? 0x20 : 0) | (random.chance(40) ? 0x10 : 0) |
                                     (random.chance(20) ? 0x100 : 0));
        word(rdram, task(i) + 8, work);
        word(rdram, task(i) + 0x10, random.chance(60) ? 1 : random.chance(80) ? 2 : random.below(5));
        word(rdram, task(i) + 0x3c, 0x80330000u + i * 8);
        word(rdram, 0x80330000u + i * 8, random.next());
        word(rdram, 0x80330004u + i * 8, random.next());
    }
    uint32_t next = 0;
    word(rdram, kAudio, chain(rdram, next, random.below(3), kScheduler + 0x26c));
    word(rdram, kGraphics, chain(rdram, next, random.below(4), kScheduler + 0x270));
    word(rdram, kWaiting, get_word(rdram, kAudio) && random.chance(70) ? 1 : 0);
    word(rdram, kRspTask, random.chance(50) ? task(next++) : 0);
    word(rdram, kRdpTask, random.chance(50) ? random.chance(40) && at(rdram, kRspTask) ? at(rdram, kRspTask) : task(next++) : 0);
    first_arrival = next;
    uint32_t link = 0;
    for (uint32_t i = 6; i-- > 0;) {
        word(rdram, kClientPool + i * 8, link);
        word(rdram, kClientPool + i * 8 + 4, 0x80321000u + i * 0x18);
        link = kClientPool + i * 8;
    }
    word(rdram, kClients, random.chance(15) ? 0 : kClientPool + random.below(6) * 8);
    word(rdram, 0x8008d0d0, random.next());
    word(rdram, 0x8008d0d4, random.next());
    word(rdram, 0x8008d0d8, random.below(2));
    word(rdram, kPicked, random.next());
    word(rdram, kPicked + 4, random.next());
}
static uint32_t any_task(Random& random) { return random.chance(20) ? 0 : task(40 + random.below(3)); }

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    int bad = 0;
    bad |= COMPARE_STARTED(func_80074380, none, 400, [](uint8_t* r, Random& random, unsigned) -> std::vector<uint32_t> {
        scene(r, random);
        return {any_task(random)};
    }, {}, 1, kInteger);
    bad |= COMPARE_STARTED(func_800743D0, s0_s1_s3, 3000, [](uint8_t* r, Random& random, unsigned) -> std::vector<uint32_t> {
        scene(r, random);
        const uint32_t rsp = any_task(random), rdp = random.chance(30) ? rsp : any_task(random);
        return {rsp, rdp, kScheduler};
    }, {});
    bad |= COMPARE_STARTED(func_80074470, none, 6000, [](uint8_t* r, Random& random, unsigned) -> std::vector<uint32_t> {
        scene(r, random);
        return {kScheduler, kPicked, kPicked + 4, random.below(4)};
    }, {}, 1, kInteger);
    bad |= COMPARE_STARTED(func_80074654, s0, 2000, [](uint8_t* r, Random& random, unsigned) -> std::vector<uint32_t> {
        scene(r, random);
        const uint32_t one = task(40 + random.below(3));
        if (random.chance(80)) word(r, one + 4, get_word(r, one + 4) & ~3);
        return {one};
    }, {}, 1, kInteger);
    bad |= COMPARE_STARTED(func_80074704, s4, 6000, [](uint8_t* r, Random& random, unsigned) -> std::vector<uint32_t> {
        scene(r, random);
        return {kScheduler};
    }, {});
    bad |= parity::compare("func_80074884", start_stale, start<func_80074884_reference>, base, 4000,
                           [](uint8_t* r, Random& random, unsigned) -> std::vector<uint32_t> {
        scene(r, random);
        return {kScheduler};
    }, {});
    // Not compared: the original reads address 0 when a processor without a task reports.
    {
        auto ram = base;
        Random random{77};
        stale_events = true;
        for (int i = 0; i < 300; ++i) {
            scene(ram.data(), random);
            recomp_context ctx{};
            ctx.r29 = address(kGuestStack);
            ctx.r4 = address(kScheduler);
            start_stale(ram.data(), &ctx);
        }
        stale_events = false;
        std::printf("func_80074884: 300 runs with stale processor events\n");
    }
    bad |= COMPARE_STARTED(func_80074AB0, none, 100, [](uint8_t* r, Random& random, unsigned) -> std::vector<uint32_t> {
        scene(r, random);
        return {random.next() & ~3u};
    }, {});
    bad |= COMPARE_STARTED(func_80074AB8, none, 1000, [](uint8_t* r, Random& random, unsigned) -> std::vector<uint32_t> {
        scene(r, random);
        return {kScheduler, kClientPool + random.below(6) * 8};
    }, {});
    bad |= COMPARE_STARTED(func_80074B40, none, 500, [](uint8_t* r, Random& random, unsigned) -> std::vector<uint32_t> {
        scene(r, random);
        return {kScheduler, 0x80322000u, random.next()};
    }, {});
    bad |= COMPARE_STARTED(func_80074B90, none, 500, [](uint8_t* r, Random& random, unsigned) -> std::vector<uint32_t> {
        scene(r, random);
        return {random.chance(50) ? kScheduler : 0x80340000u, random.next(), static_cast<uint32_t>(random.between(0, 255)),
                random.chance(50) ? random.below(56) : random.next(), random.chance(50) ? 1 : random.next()};
    }, {});
    return bad;
}
