// USA audio thread and sample cache parity against the generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

#define BODIES(X) X(80067770) X(80067B98) X(80067CF0) X(80067F5C) X(80067FB4) X(80068230) X(8006828C)
#define DECLARE(name) PARITY_BODY(func_##name);
BODIES(DECLARE)

constexpr uint32_t kFrame = 0x8008c1c0u, kUsed = 0x801105d4u, kFree = 0x801105d8u, kPages = 0x801105e0u;
constexpr uint32_t kRetraceQueue = 0x8010e510u, kTasks = 0x80320000u, kInbox = 0x80302000u;
constexpr uint32_t kPageCount = 20;

// The sound globals lie outside the harness's digest of visible state.
static void service(const char* name, uint8_t* rdram, std::vector<uint32_t> arguments) {
    constexpr struct { uint32_t start, end; } globals[] = {
        {kFrame, 0x8008c1d0u}, {0x8010e340u, 0x8010e360u}, {0x801105d0u, 0x80110780u}, {kTasks, kTasks + 0x300}};
    for (const auto& range : globals)
        for (uint32_t a = range.start; a < range.end; a += 4) arguments.push_back(static_cast<uint32_t>(get_word(rdram, a)));
    record(name, rdram, std::move(arguments));
}
static uint32_t read(uint8_t* rdram, uint32_t a) { return static_cast<uint32_t>(get_word(rdram, a)); }

extern "C" {
// Both list services do their work, so that the pages stay in order.
void func_80079890(uint8_t* rdram, recomp_context* ctx) {
    service("unlink", rdram, {low(ctx->r4)});
    const uint32_t next = read(rdram, low(ctx->r4)), previous = read(rdram, low(ctx->r4) + 4);
    if (next) word(rdram, next + 4, previous);
    if (previous) word(rdram, previous, next);
}
void func_800798C0(uint8_t* rdram, recomp_context* ctx) {
    service("link", rdram, {low(ctx->r4), low(ctx->r5)});
    const uint32_t page = low(ctx->r4), after = low(ctx->r5), next = read(rdram, after);
    word(rdram, page, next);
    word(rdram, page + 4, after);
    if (next) word(rdram, next + 4, page);
    word(rdram, after, page);
}
void func_800768B0(uint8_t* rdram, recomp_context* ctx) {
    service("allocate", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
    ctx->r2 = address(0x80330000u + static_cast<uint32_t>(calls.size()) * 0x100);
}
// The client record is on the thread's stack.
void func_80074B40(uint8_t* rdram, recomp_context* ctx) { service("client", rdram, {low(ctx->r4), low(ctx->r6)}); }
void func_800798E4(uint8_t* rdram, recomp_context* ctx) { service("close", rdram, {low(ctx->r4)}); }
void func_8007991C(uint8_t* rdram, recomp_context* ctx) { service("synthesizer", rdram, {low(ctx->r4), low(ctx->r5)}); }
void func_80079950(uint8_t* rdram, recomp_context* ctx) {
    service("physical", rdram, {low(ctx->r4)});
    ctx->r2 = address(low(ctx->r4) & 0x1fffffffu);
}
void func_80079BD8(uint8_t* rdram, recomp_context* ctx) {
    service("synthesize", rdram, {low(ctx->r4), low(ctx->r6), low(ctx->r7)});
    MEM_W(0, ctx->r5) = static_cast<int32_t>(reply(4) ? reply(900) : 0);
    ctx->r2 = address(low(ctx->r4) + reply(0x8000) - (reply(5) ? 0 : 0x5000));
}
void osAiGetLength_recomp(uint8_t* rdram, recomp_context* ctx) {
    service("samples left", rdram, {});
    ctx->r2 = address(reply(3) ? reply(2000) : reply(2) ? reply(4) : reply(0xffffffffu));
}
void osAiSetFrequency_recomp(uint8_t* rdram, recomp_context* ctx) {
    service("frequency", rdram, {low(ctx->r4)});
    // A negative request comes back as it is, close to it otherwise.
    ctx->r2 = address(low(ctx->r4) & 0x80000000u ? low(ctx->r4) : low(ctx->r4) + reply(3));
}
void osAiSetNextBuffer_recomp(uint8_t* rdram, recomp_context* ctx) { service("next buffer", rdram, {low(ctx->r4), low(ctx->r5)}); }
void osCreateMesgQueue_recomp(uint8_t* rdram, recomp_context* ctx) { service("queue", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)}); }
void osCreateThread_recomp(uint8_t* rdram, recomp_context* ctx) {
    service("thread", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10),
                              stacked(rdram, ctx, 0x14)});
}
void osStartThread_recomp(uint8_t* rdram, recomp_context* ctx) { service("start", rdram, {low(ctx->r4)}); }
void osPiStartDma_recomp(uint8_t* rdram, recomp_context* ctx) {
    service("read ROM", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10),
                                stacked(rdram, ctx, 0x14), stacked(rdram, ctx, 0x18)});
}
void osSendMesg_recomp(uint8_t* rdram, recomp_context* ctx) {
    std::vector<uint32_t> all = {low(ctx->r4), low(ctx->r5), low(ctx->r6)};
    for (uint32_t i = 0; i < 0x58; i += 4) all.push_back(read(rdram, low(ctx->r5) + i));
    service("send", rdram, std::move(all));
}
// The inbox holds a count and up to 16 retrace messages; the last one quits.
void osRecvMesg_recomp(uint8_t* rdram, recomp_context* ctx) {
    service("receive", rdram, {low(ctx->r4), low(ctx->r6)});
    // A save state can replace the thread's stack while it waits. The original keeps
    // values there, and its message is the last word of the frame.
    if (low(ctx->r5) != kGuestStack - 4)
        for (uint32_t a = low(ctx->r29); a < kGuestStack; a += 4) word(rdram, a, reply(0xffffffffu) ^ a);
    if (low(ctx->r4) == kRetraceQueue) {
        const uint32_t index = read(rdram, kInbox);
        word(rdram, kInbox, index + 1);
        MEM_W(0, ctx->r5) = static_cast<int32_t>(kInbox + 8 + (index & 15) * 8);
    } else {
        MEM_W(0, ctx->r5) = static_cast<int32_t>(kTasks + reply(3) * 0x100 + 0x70);
    }
}
}

// Some pages in the used list by rising ROM address, the others in the free list.
static void state(uint8_t* rdram, Random& random) {
    const uint32_t frame = random.chance(5) ? 0xffffffffu : random.below(5000);
    word(rdram, kFrame, frame);
    word(rdram, 0x8008c1c4u, random.below(15));
    word(rdram, 0x8008c1c8u, random.below(2));
    word(rdram, 0x8008c1ccu, random.below(2));
    word(rdram, 0x8010e340u, 0x80098f08u);
    word(rdram, 0x8010e344u, 0x80098f00u + random.below(8) * 8);
    for (uint32_t i = 0; i < 2; ++i) word(rdram, 0x8010e348u + i * 4, 0x80310000u + i * 0x8000);
    const uint32_t step = random.between(1, 60) * 16;
    word(rdram, 0x80110770u, step - 16);
    word(rdram, 0x80110774u, step);
    word(rdram, 0x80110778u, step + 96);
    for (uint32_t i = 0; i < 3; ++i) {
        const uint32_t task = kTasks + i * 0x100;
        word(rdram, 0x8010e350u + i * 4, task);
        for (uint32_t a = 0; a < 0x90; a += 4) word(rdram, task + a, random.next());
        word(rdram, task, 0x80340000u + i * 0x1000);
        half(rdram, task + 4, random.between(0, 1000));
        half(rdram, task + 0x70, 2);
        word(rdram, task + 0x74, task);
    }

    const uint32_t used = random.chance(15) ? 0 : random.chance(20) ? kPageCount : random.below(kPageCount);
    uint32_t order[kPageCount], rom = 0x2fca70u;
    for (uint32_t i = 0; i < kPageCount; ++i) order[i] = kPages + i * 20;
    for (uint32_t i = kPageCount - 1; i > 0; --i) std::swap(order[i], order[random.below(i + 1)]);
    for (uint32_t i = 0; i < kPageCount; ++i) {
        const bool first = i == 0 || i == used, last = i == used - 1 || i == kPageCount - 1;
        rom += random.below(0x1000) & ~1u;
        word(rdram, order[i], last ? 0 : order[i + 1]);
        word(rdram, order[i] + 4, first ? 0 : order[i - 1]);
        word(rdram, order[i] + 8, rom);
        word(rdram, order[i] + 12, frame - random.below(4));
        word(rdram, order[i] + 16, 0x80350000u + i * 0x800);
    }
    word(rdram, kUsed, used ? order[0] : 0);
    word(rdram, kFree, used < kPageCount ? order[used] : 0);
    byte(rdram, 0x801105d0u, random.below(2));
}

static std::vector<uint32_t> setup(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    constexpr uint32_t synthesizer = 0x80300000u, frame = 0x80300100u;
    for (uint32_t i = 0; i < 8; ++i) word(rdram, synthesizer + i * 4, random.next());
    word(rdram, synthesizer + 20, 0x8010e240u);
    // 60 retraces give whole numbers. The last pair needs an unsigned count.
    const unsigned kind = random.below(5);
    word(rdram, frame, kind == 4 ? 0 : kind == 3 ? static_cast<uint32_t>(-random.between(1, 9000)) : random.pick({22050, 11025, 32000}));
    word(rdram, frame + 4, kind == 4 ? 0x80000000u + random.next() / 4 : random.pick({1, 2, 3, 60}));
    word(rdram, frame + 8, random.pick({0x1000, 0x800, 0x1234}));
    return {0x80098f08u, 0x80098f00u + random.below(8) * 8, synthesizer, random.below(128), frame};
}

static std::vector<uint32_t> inbox(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    word(rdram, kInbox, 0);
    for (uint32_t i = 0; i < 16; ++i) {
        half(rdram, kInbox + 8 + i * 8, i == 15 ? 10 : random.pick({1, 1, 1, 1, 1, 4, 0, 5, 9, 10, 11}));
        word(rdram, kInbox + 12 + i * 8, random.next());
    }
    return {0};
}

static std::vector<uint32_t> frame(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    return {kTasks + random.below(3) * 0x100, random.chance(20) ? 0 : kTasks + random.below(3) * 0x100};
}

static std::vector<uint32_t> fetch(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    const uint32_t page = kPages + random.below(kPageCount) * 20;
    const uint32_t rom = read(rdram, page + 8) + static_cast<uint32_t>(random.pick({0, 1, 9, 1000, 2000, 2047, 2048, -1, -2, -700, 3000}));
    const uint32_t left = read(rdram, page + 8) + 0x800 - rom;
    return {rom, random.chance(25) ? left + static_cast<uint32_t>(random.between(-1, 1)) : static_cast<uint32_t>(random.between(0, 320)),
            random.next()};
}

static std::vector<uint32_t> callback(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    return {0x80300000u + random.below(16) * 4};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80067770, base, 1000, setup, {}) |
           // The loop's condition is a constant on the way in.
           COMPARE_BODY(func_80067B98, base, 1500, inbox, {0x80066fd1}) |
           COMPARE_BODY(func_80067CF0, base, 3000, frame, {}, 1, kInteger) |
           COMPARE_BODY(func_80067F5C, base, 1000, frame, {}) |
           COMPARE_BODY(func_80067FB4, base, 4000, fetch, {}, 1, kInteger) |
           COMPARE_BODY(func_80068230, base, 200, callback, {}, 1, kInteger) |
           COMPARE_BODY(func_8006828C, base, 2000, callback, {});
}
