// USA audio library parity, effect player: its event handler, the calls the
// game makes and the bank file reader, against the generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

#define CALLS(X) X(80077310) X(80077360) X(80077390) X(800773D0) X(80077430) X(80077490) X(800774F0) X(80077550) \
    X(800775C0) X(80077610)
#define DECLARE(name) PARITY_BODY(func_##name);
CALLS(DECLARE)
DECLARE(80076910) DECLARE(8007699C) DECLARE(80076EE4) DECLARE(80077124) DECLARE(80077270) DECLARE(800773B0)

constexpr uint32_t kHeap = 0x80300000u, kHeapSize = 0xc00, kPlayer = kHeap, kSetup = kHeap + 0x70;
constexpr uint32_t kStates = kHeap + 0x100, kStateSize = 48, kStateCount = 6;
constexpr uint32_t kSounds = kHeap + 0x300, kEnvelopes = kHeap + 0x380, kItems = kHeap + 0x400, kItemCount = 8;
constexpr uint32_t kMemory = kHeap + 0x600, kSeed = kHeap + 0xbf0;

// Everything the audio code can have written before a service call.
static uint32_t heap_digest(uint8_t* rdram) {
    uint32_t hash = 1;
    for (uint32_t a = kHeap; a < kHeap + kHeapSize; a += 4) hash = (hash ^ static_cast<uint32_t>(get_word(rdram, a))) * 16777619u;
    return hash;
}
static void service(const char* name, uint8_t* rdram, std::vector<uint32_t> arguments) {
    arguments.push_back(heap_digest(rdram));
    record(name, rdram, std::move(arguments));
}
static uint32_t get(uint8_t* rdram, uint32_t a) { return static_cast<uint32_t>(get_word(rdram, a)); }
static uint32_t get_byte(uint8_t* rdram, uint32_t a) { return MEM_BU(0, address(a)); }

extern "C" {
void osSetIntMask_recomp(uint8_t* rdram, recomp_context* ctx) {
    service("interrupt mask", rdram, {low(ctx->r4)});
    ctx->r2 = address(reply(0x3fffffu) + 2);
}
void func_80079890(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t item = low(ctx->r4), next = get(rdram, item), previous = get(rdram, item + 4);
    service("unlink", rdram, {item});
    if (next) word(rdram, next + 4, previous);
    if (previous) word(rdram, previous, next);
}
void func_800798C0(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t item = low(ctx->r4), after = low(ctx->r5), next = get(rdram, after);
    service("link", rdram, {item, after});
    word(rdram, item, next);
    word(rdram, item + 4, after);
    if (next) word(rdram, next + 4, item);
    word(rdram, after, item);
}
void func_800768B0(uint8_t* rdram, recomp_context* ctx) {
    service("allocate", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
    ctx->r2 = address(kMemory + 0x100 * reply(4));
}
// An event lies on the caller's stack, where unused fields hold anything.
void func_8007FDCC(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t event = low(ctx->r5);
    const int type = get_half(rdram, event);
    std::vector<uint32_t> seen{low(ctx->r4), low(ctx->r6), static_cast<uint32_t>(type)};
    if (type != 5) seen.push_back(get(rdram, event + 4));
    if (type == 2 || type == 8) seen.push_back(get_byte(rdram, event + 8));
    if (type == 3) seen.push_back(static_cast<uint32_t>(get_half(rdram, event + 8)));
    if (type == 4) seen.push_back(get(rdram, event + 8));
    service("post", rdram, seen);
}
void func_8007FEF0(uint8_t* rdram, recomp_context* ctx) {
    service("next event", rdram, {low(ctx->r4), low(ctx->r5), get(rdram, kSeed)});
    const uint32_t event = low(ctx->r5), choice = reply(0x40000000u);
    const uint32_t state = (choice >> 4) % kStateCount, value = choice * 2654435761u;
    uint32_t type = choice % 11;
    // Only a sound that has started can decay.
    if (type == 6 && !get(rdram, kStates + state * kStateSize + 0x1c)) type = 7;
    static constexpr uint32_t pitches[] = {0x3f800000u, 0x40000000u, 0x3f000000u, 0, 0x38d1b716u, 0xbf800000u, 0x3dcccccdu, 0x3f3504f3u};
    half(rdram, event, type == 10 ? -1 : static_cast<int>(type));
    word(rdram, event + 4, kStates + state * kStateSize);
    word(rdram, event + 8, type == 4 ? pitches[value >> 29] : value);
    ctx->r2 = (choice >> 8) % 4 == 0 ? address(1 + (choice >> 12) % 20000) : 0;
}
void func_8007FF7C(uint8_t* rdram, recomp_context* ctx) { service("queue", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)}); }
void func_8007FFF0(uint8_t* rdram, recomp_context* ctx) { service("add player", rdram, {low(ctx->r4), low(ctx->r5)}); }
void func_80080690(uint8_t* rdram, recomp_context* ctx) { service("remove player", rdram, {low(ctx->r4), low(ctx->r5)}); }
void func_80080128(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t setup = low(ctx->r6);
    service("borrow voice", rdram, {low(ctx->r4), low(ctx->r5), static_cast<uint32_t>(get_half(rdram, setup)),
                                    static_cast<uint32_t>(get_half(rdram, setup + 2)), get_byte(rdram, setup + 4)});
    ctx->r2 = address(reply(2));
}
#define VOICE_CALL(name, title, count) \
    void name(uint8_t* rdram, recomp_context* ctx) { \
        std::vector<uint32_t> seen{low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)}; \
        seen.resize(count); \
        service(title, rdram, seen); \
    }
VOICE_CALL(func_80080270, "wave", 3)
VOICE_CALL(func_80080300, "pan", 3)
VOICE_CALL(func_80080390, "volume", 4)
VOICE_CALL(func_80080430, "pitch", 3)
VOICE_CALL(func_800804C0, "echo", 3)
VOICE_CALL(func_80080560, "stop voice", 2)
VOICE_CALL(func_800805E0, "return voice", 2)
void func_80077030(uint8_t* rdram, recomp_context* ctx) {
    service("locate instrument", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r7)});
}
}

static void player(uint8_t* rdram, Random& random) {
    for (uint32_t a = kHeap; a < kHeap + kHeapSize; a += 4) word(rdram, a, random.next());
    word(rdram, 0x8008d0f0u, 0x80200000u + random.below(1000) * 4);
    word(rdram, kPlayer + 0x3c, random.below(kStateCount));
    word(rdram, kPlayer + 0x40, kStates);
    word(rdram, kPlayer + 0x44, random.chance(10) ? 0 : random.below(kStateCount + 1));
    word(rdram, kPlayer + 0x48, 16000);
    half(rdram, kPlayer + 0x28, random.between(-1, 9));
    word(rdram, kPlayer + 0x2c, kStates + random.below(kStateCount) * kStateSize);
    for (uint32_t i = 0; i < kStateCount; ++i) {
        const uint32_t state = kStates + i * kStateSize;
        word(rdram, state + 0x1c, kSounds + 16 * random.below(4));
        half(rdram, state + 0x20, random.between(0, 10));
        floating(rdram, state + 0x24, random.chance(90) ? random.range(0.0001f, 3.0f) : random.range(-1.0f, -0.001f));
        word(rdram, state + 0x28, random.chance(60) ? 1 : random.below(3));
        half(rdram, state + 0x2c, random.chance(80) ? random.between(0, 32767) : random.between(-32768, 32767));
        byte(rdram, state + 0x2e, random.between(0, 127));
    }
    for (uint32_t i = 0; i < 4; ++i) {
        const uint32_t sound = kSounds + 16 * i, envelope = kEnvelopes + 16 * i;
        word(rdram, sound, envelope);
        byte(rdram, sound + 12, random.between(0, 127));
        byte(rdram, sound + 13, random.between(0, 127));
        word(rdram, envelope, random.chance(20) ? 0x7fffffffu : random.below(3000000));
        word(rdram, envelope + 4, random.chance(30) ? 0xffffffffu : random.chance(20) ? 0x7ffffff0u : random.below(9000000));
        word(rdram, envelope + 8, random.chance(30) ? 0 : random.chance(20) ? 0x7fffff00u : random.below(90000));
        byte(rdram, envelope + 12, random.between(0, 127));
        byte(rdram, envelope + 13, random.between(0, 127));
    }
    uint32_t before[2] = {kPlayer + 0x14, kPlayer + 0x1c};
    const unsigned waiting = random.pick({0, 60, 90});
    for (uint32_t i = 0; i < kItemCount; ++i) {
        const uint32_t item = kItems + ((i * 3) % kItemCount) * 28;
        uint32_t& at = before[random.chance(waiting)];
        word(rdram, at, item);
        word(rdram, item + 4, at);
        at = item;
        word(rdram, item + 8, random.below(5000));
        half(rdram, item + 12, random.between(0, 8));
        word(rdram, item + 16, kStates + random.below(random.chance(50) ? 2 : kStateCount) * kStateSize);
    }
    for (uint32_t at : before) word(rdram, at, 0);
}
static std::vector<uint32_t> handler(uint8_t* rdram, Random& random, unsigned) {
    player(rdram, random);
    const uint32_t type = static_cast<uint32_t>(get_half(rdram, kPlayer + 0x28));
    const uint32_t state = get(rdram, kPlayer + 0x2c);
    if (type == 4) floating(rdram, kPlayer + 0x30, random.range(-0.001f, 2.0f));
    if (type != 6 && random.chance(15)) {
        word(rdram, state + 0x1c, 0);
    }
    return {kPlayer};
}
static std::vector<uint32_t> call(uint8_t* rdram, Random& random, unsigned) {
    player(rdram, random);
    return {kPlayer, random.next()};
}
static std::vector<uint32_t> place(uint8_t* rdram, Random& random, unsigned) {
    player(rdram, random);
    word(rdram, kPlayer + 0x3c, random.below(kStateCount));
    return {kPlayer, random.below(kStateCount) ^ (random.chance(20) ? 0x30000u : 0u)};
}
static std::vector<uint32_t> prepare(uint8_t* rdram, Random& random, unsigned) {
    player(rdram, random);
    for (uint32_t i = 0; i < kStateCount; ++i)
        if (random.chance(30)) word(rdram, kStates + i * kStateSize + 0x1c, 0);
    return {kPlayer, kSounds + 16 * random.below(4)};
}
static std::vector<uint32_t> events(uint8_t* rdram, Random& random, unsigned) {
    player(rdram, random);
    return {kPlayer + 0x14, kStates + random.below(2) * kStateSize};
}
static std::vector<uint32_t> setup(uint8_t* rdram, Random& random, unsigned) {
    player(rdram, random);
    word(rdram, kSetup, random.below(6));
    word(rdram, kSetup + 4, random.below(40));
    word(rdram, kSetup + 8, random.next());
    return {kPlayer, kSetup};
}
static std::vector<uint32_t> bank_file(uint8_t* rdram, Random& random, unsigned) {
    for (uint32_t a = kHeap; a < kHeap + kHeapSize; a += 4) word(rdram, a, random.next());
    half(rdram, kHeap, random.chance(90) ? 0x4231 : 0x4232);
    half(rdram, kHeap + 2, random.between(-1, 4));
    // An offset that leads to address 0 stands for a missing entry.
    const auto offset = [&](uint32_t value) { return random.chance(20) ? 0u - kHeap : value; };
    for (uint32_t i = 0; i < 4; ++i) {
        word(rdram, kHeap + 4 + i * 4, offset(0x100 + 0x40 * random.below(4)));
        const uint32_t bank = kHeap + 0x100 + 0x40 * i;
        half(rdram, bank, random.between(-1, 4));
        byte(rdram, bank + 2, random.chance(20));
        word(rdram, bank + 8, random.chance(50) ? 0 : 0x300 + 16 * random.below(8));
        for (uint32_t j = 0; j < 4; ++j) word(rdram, bank + 12 + j * 4, offset(0x300 + 16 * random.below(8)));
    }
    return {kHeap, 0x00300000u + random.below(1000) * 16};
}

// The original takes these two arguments in s2 and s3.
template <Body body> static void in_saved_registers(uint8_t* rdram, recomp_context* ctx) {
    ctx->r18 = ctx->r4;
    ctx->r19 = ctx->r5;
    ctx->r4 = ctx->r5 = 0;
    body(rdram, ctx);
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    int failed = 0;
    failed |= compare("func_80076910", in_saved_registers<func_80076910>, in_saved_registers<func_80076910_reference>,
                      base, 3000, events, {});
    failed |= COMPARE_BODY(func_8007699C, base, 12000, handler, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80076EE4, base, 1000, setup, {});
    failed |= COMPARE_BODY(func_80077124, base, 4000, bank_file, {});
    failed |= COMPARE_BODY(func_80077270, base, 3000, prepare, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_800773B0, base, 500, call, {}, 1, kInteger);
#define COMPARE(name) failed |= COMPARE_BODY(func_##name, base, 1000, &func_##name == &func_80077310 ? place : call, {});
    CALLS(COMPARE)
    return failed;
}
