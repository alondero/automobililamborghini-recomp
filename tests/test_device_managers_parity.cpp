// USA cartridge and video manager parity against its generated ROM oracle. The
// video thread never ends, so a stand-in leaves it after a number of messages.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_80079950);
PARITY_BODY(func_8007E490);
PARITY_BODY(func_800740E0);
PARITY_BODY(func_8007ED10);
PARITY_BODY(func_8007EE98);
PARITY_BODY(func_8007F200);
PARITY_BODY(func_8007F240);
PARITY_BODY(func_8007F280);
PARITY_BODY(func_80086110);
PARITY_BODY(func_80086510);

constexpr uint32_t kFrames = 0x8008d140u, kShown = 0x8008d1a0u, kNext = 0x8008d1a4u, kQueue = 0x80310000u;
constexpr int kMessages = 40;
static uint32_t seed = 1;
static Random machine{1};
static int messages = 0;
static void* leave[5];

static uint32_t at(uint8_t* rdram, uint32_t a) { return static_cast<uint32_t>(get_word(rdram, a)); }

// The managers' own storage is outside the state every record digests.
static void note(const char* name, uint8_t* rdram, std::vector<uint32_t> arguments) {
    uint32_t hash = 2166136261u;
    for (const auto& [start, end] : {std::pair{0x8008d0a0u, 0x8008d0bcu}, {0x8008d140u, 0x8008d200u},
                                     {0x8011dc50u, 0x8011dc84u}, {0x8011eec0u, 0x8011eed0u}})
        for (uint32_t a = start; a < end; a += 4) hash = (hash ^ at(rdram, a)) * 16777619u;
    arguments.push_back(hash);
    record(name, rdram, std::move(arguments));
}

extern "C" {
void func_8007E0E0(uint8_t* rdram, recomp_context* ctx) {
    note("interrupts off", rdram, {});
    ctx->r2 = reply(2);
    // The retrace that came just before may have exchanged the two frames.
    if (machine.chance(30)) {
        const uint32_t shown = at(rdram, kShown);
        word(rdram, kShown, at(rdram, kNext));
        word(rdram, kNext, shown);
    }
}
void func_8007E100(uint8_t* rdram, recomp_context* ctx) {
    note("interrupts back", rdram, {low(ctx->r4)});
    word(rdram, kFrames + 4, machine.next());
}
void func_80080890(uint8_t* rdram, recomp_context* ctx) {
    note("translate address", rdram, {low(ctx->r4)});
    ctx->r2 = address(machine.next());
}
void func_80086520(uint8_t* rdram, recomp_context* ctx) {
    note("cycle counter", rdram, {});
    ctx->r2 = address(machine.next());
}
void func_8008619C(uint8_t* rdram, recomp_context*) {
    note("run timers", rdram, {});
    word(rdram, 0x8011eec8, machine.next());
}
void func_80085C10(uint8_t* rdram, recomp_context*) {
    note("show next frame", rdram, {});
    const uint32_t shown = at(rdram, kShown);
    word(rdram, kShown, at(rdram, kNext));
    word(rdram, kNext, shown);
    half(rdram, shown + 2, machine.chance(90) ? machine.below(4) : machine.next() & 0xffff);
    word(rdram, shown + 0x10, machine.chance(30) ? 0 : machine.next());
    word(rdram, shown + 0x14, machine.next());
}

static void receive(uint8_t* rdram, recomp_context* ctx) {
    note("receive", rdram, {low(ctx->r4), low(ctx->r6)});
    if (++messages > kMessages) __builtin_longjmp(leave, 1);
    const uint32_t event = 0x80320000u + machine.below(4) * 0x18;
    half(rdram, event, machine.chance(70) ? 13 : machine.chance(60) ? 14 : machine.pick({0, 12, 15, 0x10d, -13}));
    word(rdram, low(ctx->r5), event);
    ctx->r2 = 0;
}
#define RUNTIME(name, body) \
    void name(uint8_t* rdram, recomp_context* ctx) { body; } \
    void name##_recomp(uint8_t* rdram, recomp_context* ctx) { body; }
RUNTIME(osRecvMesg, receive(rdram, ctx))
RUNTIME(osSendMesg, note("send", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)}); ctx->r2 = address(machine.next()))
RUNTIME(osGetThreadPri, note("priority", rdram, {low(ctx->r4)}); ctx->r2 = address(machine.pick({0, 10, 107, 149, 150, 151, 254, -1})))
RUNTIME(osSetThreadPri, note("set priority", rdram, {low(ctx->r4), low(ctx->r5)}))
RUNTIME(osCreateMesgQueue, note("create queue", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), at(rdram, 0x8008d1d0)}))
RUNTIME(osSetEventMesg, note("event", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)}))
RUNTIME(osCreateThread, note("create thread", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7),
                                                      stacked(rdram, ctx, 0x10), stacked(rdram, ctx, 0x14)}))
RUNTIME(osStartThread, note("start thread", rdram, {low(ctx->r4)}))
RUNTIME(__osViInit, (void)ctx; note("start video", rdram, {}))
#undef RUNTIME
}

template <Body body>
__attribute__((noinline)) static void start(uint8_t* rdram, recomp_context* ctx) {
    machine = Random{seed};
    messages = 0;
    if (__builtin_setjmp(leave) == 0) body(rdram, ctx);
}
#define COMPARE_STARTED(symbol, ...) parity::compare(#symbol, start<symbol>, start<symbol##_reference>, base, __VA_ARGS__)

static void scene(uint8_t* rdram, Random& random) {
    seed = random.next() | 1;
    for (const auto& [low_end, high_end] : {std::pair{0x8008d0a0u, 0x8008d0bcu}, {0x8008d140u, 0x8008d1a0u}, {0x8008d1e0u, 0x8008d1fcu},
                                            {0x8011dc50u, 0x8011dc84u}, {0x8011eec0u, 0x8011eed0u}, {0x8011e000u, 0x8011e040u}})
        for (uint32_t a = low_end; a < high_end; a += 4) word(rdram, a, random.next());
    const bool swapped = random.chance(50);
    word(rdram, kShown, kFrames + (swapped ? 0x30 : 0));
    word(rdram, kNext, kFrames + (swapped ? 0 : 0x30));
    for (uint32_t frame : {kFrames, kFrames + 0x30}) half(rdram, frame + 2, static_cast<int>(random.below(4)));
    word(rdram, 0x8008d1d0, random.chance(50) ? 0 : random.next());
    word(rdram, 0x8008d0a0, random.chance(75) ? 0 : random.next() | 1);
    word(rdram, 0x8008d1e0, random.chance(75) ? 0 : random.next() | 1);
    if (random.chance(50)) word(rdram, 0x8008d5d0, 0x8011e000);
    if (random.chance(40)) word(rdram, 0x8011eec4, 0xffffff00u + random.below(256));
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    const auto plain = [](uint8_t* r, Random& random, unsigned) -> std::vector<uint32_t> {
        scene(r, random);
        return {};
    };
    const auto priority = [](Random& random) { return static_cast<uint32_t>(random.pick({150, 150, 254, 0, 107, -1})); };
    int bad = 0;
    bad |= COMPARE_STARTED(func_80079950, 4000, [](uint8_t* r, Random& random, unsigned) -> std::vector<uint32_t> {
        scene(r, random);
        const uint32_t edge = static_cast<uint32_t>(random.pick({0, 0x40000000})) * 2 + random.below(8) * 0x20000000u;
        return {random.chance(60) ? edge + static_cast<uint32_t>(random.between(-2, 2)) : random.next()};
    }, {}, 1, kInteger);
    bad |= COMPARE_STARTED(func_8007E490, 100, plain, {});
    bad |= COMPARE_STARTED(func_800740E0, 2000, [&](uint8_t* r, Random& random, unsigned) -> std::vector<uint32_t> {
        scene(r, random);
        return {priority(random), kQueue, random.next(), random.next()};
    }, {});
    bad |= COMPARE_STARTED(func_8007ED10, 2000, [&](uint8_t* r, Random& random, unsigned) -> std::vector<uint32_t> {
        scene(r, random);
        return {priority(random)};
    }, {});
    bad |= COMPARE_STARTED(func_8007EE98, 2000, [](uint8_t* r, Random& random, unsigned) -> std::vector<uint32_t> {
        scene(r, random);
        return {random.chance(50) ? 0x8008d1e0u : 0x8008d0a0u};
    }, {0x8007e38c});
    bad |= COMPARE_STARTED(func_8007F200, 300, plain, {}, 1, kInteger);
    bad |= COMPARE_STARTED(func_8007F240, 300, plain, {}, 1, kInteger);
    bad |= COMPARE_STARTED(func_8007F280, 500, [](uint8_t* r, Random& random, unsigned) -> std::vector<uint32_t> {
        scene(r, random);
        return {random.next()};
    }, {});
    bad |= COMPARE_STARTED(func_80086110, 200, plain, {});
    bad |= COMPARE_STARTED(func_80086510, 100, plain, {}, 1, kInteger);
    return bad;
}
