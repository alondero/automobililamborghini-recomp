// USA start-up thread parity against its generated ROM oracles. Two of the
// threads never end: one leaves through a stand-in, the other through its pause.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(BootMain);
PARITY_BODY(BootIdleThread);
PARITY_BODY(func_80008E08);
PARITY_BODY(func_8000A520);
PARITY_BODY(func_8000A5FC);

constexpr uint32_t kScheduler = 0x80098788u, kSerial = 0x80098278u;
constexpr uint32_t kTypes = 0x80300000u;        // the types of the waiting messages, then their number
constexpr uint32_t kMessages = 0x80300100u;
static void* leave[5];
static int turns = 0;
static uint32_t held = 0;                       // where the last message was put

static void registers(const char* name, uint8_t* rdram, recomp_context* ctx, int count, int stack_words = 0) {
    const uint32_t all[] = {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)};
    std::vector<uint32_t> arguments(all, all + count);
    for (int i = 0; i < stack_words; ++i) arguments.push_back(stacked(rdram, ctx, 0x10 + i * 4));
    record(name, rdram, std::move(arguments));
}

static void receive(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t queue = low(ctx->r4), to = low(ctx->r5);
    // Where the message goes is an address on the caller's stack.
    record("receive", rdram, {queue, to != 0, low(ctx->r6)});
    ctx->r2 = 0;
    if (queue == kScheduler) {
        const uint32_t count = static_cast<uint32_t>(get_word(rdram, kScheduler + 8));
        word(rdram, kMessages, 0x01230000u | static_cast<uint32_t>(get_half(rdram, kTypes + count * 2) & 0xffff));
        half(rdram, kMessages, get_half(rdram, kTypes + count * 2));
        word(rdram, to, kMessages);
        word(rdram, kScheduler + 8, count - 1);
    } else if (queue == kSerial) {
        if (++turns == 24) __builtin_longjmp(leave, 1);
        word(rdram, to, reply(2) ? 0x10e1u : reply(2) ? 0x10e0u : reply(0x20000));
        held = to;
    }
}
static void send(uint8_t* rdram, recomp_context* ctx) {
    // The message is the address of the thread's own copy, which is on its stack.
    const uint32_t message = low(ctx->r5);
    record("send", rdram, {low(ctx->r4), message == held, static_cast<uint32_t>(get_word(rdram, message)), low(ctx->r6)});
    ctx->r2 = 0;
}

extern "C" {
#define SERVICE(name, count, stack_words) \
    void name(uint8_t* rdram, recomp_context* ctx) { registers(#name, rdram, ctx, count, stack_words); }
SERVICE(func_80073DD0, 1, 0)
SERVICE(func_800740E0, 4, 0)
SERVICE(func_80075CD0, 2, 0)
SERVICE(func_80074DF4, 1, 0)
#undef SERVICE
#define RUNTIME(name, count, stack_words) \
    static void run_##name(uint8_t* rdram, recomp_context* ctx) { registers(#name, rdram, ctx, count, stack_words); } \
    void name(uint8_t* rdram, recomp_context* ctx) { run_##name(rdram, ctx); } \
    void name##_recomp(uint8_t* rdram, recomp_context* ctx) { run_##name(rdram, ctx); }
RUNTIME(__osInitialize_common, 0, 0)
RUNTIME(osCreateMesgQueue, 3, 0)
RUNTIME(osCreateThread, 4, 2)
RUNTIME(osStartThread, 1, 0)
RUNTIME(osSetThreadPri, 2, 0)
RUNTIME(osSetEventMesg, 3, 0)
RUNTIME(osPiStartDma, 4, 3)
#undef RUNTIME
void osRecvMesg(uint8_t* rdram, recomp_context* ctx) { receive(rdram, ctx); }
void osRecvMesg_recomp(uint8_t* rdram, recomp_context* ctx) { receive(rdram, ctx); }
void osSendMesg(uint8_t* rdram, recomp_context* ctx) { send(rdram, ctx); }
void osSendMesg_recomp(uint8_t* rdram, recomp_context* ctx) { send(rdram, ctx); }
// A branch to itself: the thread is done and only waits.
void pause_self(uint8_t* rdram) {
    record("idle", rdram, {});
    __builtin_longjmp(leave, 1);
}
}

template <Body body> __attribute__((noinline)) static void thread(uint8_t* rdram, recomp_context* ctx) {
    turns = 0;
    if (__builtin_setjmp(leave) == 0) body(rdram, ctx);
}

static std::vector<uint32_t> start(uint8_t* rdram, Random& random, unsigned) {
    word(rdram, 0x80088db8, random.chance(50) ? 0 : random.next());
    return {random.next()};
}
static std::vector<uint32_t> messages(uint8_t* rdram, Random& random, unsigned) {
    const int count = random.chance(20) ? 0 : random.between(1, 12);
    word(rdram, kScheduler + 8, static_cast<uint32_t>(count));
    for (int i = 0; i < 16; ++i) half(rdram, kTypes + static_cast<uint32_t>(i) * 2, random.pick({1, 2, 2, 4, 5, 5, 0, -1, 3}));
    half(rdram, 0x80098270, random.between(-3, 3));
    half(rdram, 0x80098272, random.between(-1, 2));
    return {random.next(), random.next(), random.below(0x100000)};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(BootMain, base, 64, start, {}) |
           compare("BootIdleThread", thread<BootIdleThread>, thread<BootIdleThread_reference>, base, 200, start, {}) |
           COMPARE_BODY(func_80008E08, base, 1000, messages, {}) |
           COMPARE_BODY(func_8000A520, base, 2000, messages, {}) |
           compare("func_8000A5FC", thread<func_8000A5FC>, thread<func_8000A5FC_reference>, base, 500, start, {});
}
