// USA audio library parity, mixer: players, voice lists, update records and the
// command list of one audio frame, against the generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

#define BODIES(X) X(80080880) X(800798E4) X(8007991C) X(80079A98) X(80079AF0) X(80079B28) X(80079B88) X(80079BA0) \
    X(80079BD8) X(80080690)
#define DECLARE(name) PARITY_BODY(func_##name);
BODIES(DECLARE)

constexpr uint32_t kHeap = 0x80300000u, kMixer = kHeap, kPlayers = kHeap + 0x100, kStage = kHeap + 0x200;
constexpr uint32_t kUpdates = kHeap + 0x240, kVoices = kHeap + 0x300, kCount = kHeap + 0x3f0, kCommands = kHeap + 0x400;
constexpr uint32_t kMixerPointer = 0x8008d0f0u, kEmptied = kHeap + 0x5f0,
    kDueNow = 0x80070100u, kPull = 0x80070200u, kSet = 0x80070300u;

// Everything the audio code can have written before a service call.
static uint32_t heap_digest(uint8_t* rdram) {
    uint32_t hash = static_cast<uint32_t>(get_word(rdram, kMixerPointer));
    for (uint32_t a = kHeap; a < kHeap + 0x600; a += 4) hash = (hash ^ static_cast<uint32_t>(get_word(rdram, a))) * 16777619u;
    return hash;
}
static void service(const char* name, uint8_t* rdram, std::vector<uint32_t> arguments) {
    arguments.push_back(heap_digest(rdram));
    record(name, rdram, std::move(arguments));
}
static uint32_t get(uint8_t* rdram, uint32_t a) { return static_cast<uint32_t>(get_word(rdram, a)); }

extern "C" {
void osSetIntMask_recomp(uint8_t* rdram, recomp_context* ctx) {
    service("interrupt mask", rdram, {low(ctx->r4)});
    ctx->r2 = address(reply(0x3fffffu) + 2);
    // Another thread took the last player just before interrupts were off.
    if (get(rdram, kEmptied) == 1) word(rdram, kMixer, 0);
}
void func_80079E70(uint8_t* rdram, recomp_context* ctx) { service("build", rdram, {low(ctx->r4), low(ctx->r5)}); }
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
}
static void due_now(uint8_t* rdram, recomp_context* ctx) {
    service("player", rdram, {low(ctx->r4)});
    ctx->r2 = address(reply(8) == 0 ? 0 : 200 + reply(12000));
}
static void set_stage(uint8_t* rdram, recomp_context* ctx) {
    service("stage value", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
}
static void pull(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t commands = stacked(rdram, ctx, 0x10);
    service("stage pull", rdram, {low(ctx->r4), static_cast<uint32_t>(get_half(rdram, low(ctx->r5))), low(ctx->r6),
                                  low(ctx->r7), commands});
    ctx->r2 = address(commands + 8 * reply(4));
}

// Links `count` records of `stride` bytes after `head`, with back links.
static void chain(uint8_t* rdram, uint32_t head, uint32_t items, uint32_t stride, uint32_t count) {
    uint32_t before = head;
    for (uint32_t i = 0; i < count; ++i) {
        word(rdram, before, items + i * stride);
        word(rdram, items + i * stride + 4, before);
        before = items + i * stride;
    }
    word(rdram, before, 0);
}
static void sound_system(uint8_t* rdram, Random& random) {
    for (uint32_t a = kHeap; a < kHeap + 0x600; a += 4) word(rdram, a, random.next());
    word(rdram, kMixerPointer, kMixer);
    const uint32_t players = random.below(5);
    uint32_t before = kMixer;
    const int time = random.chance(10) ? 0x7fffff00 : random.between(0, 1000000);
    for (uint32_t i = 0; i < players; ++i) {
        const uint32_t player = kPlayers + (players - 1 - i) * 0x20;
        word(rdram, before, player);
        word(rdram, player + 8, kDueNow);
        word(rdram, player + 16, static_cast<uint32_t>(time) + random.below(random.chance(50) ? 3000 : 300));
        before = player;
    }
    word(rdram, before, 0);
    chain(rdram, kMixer + 4, kVoices, 8, random.below(4));
    chain(rdram, kMixer + 0x14, kVoices + 0x40, 8, random.below(5));
    word(rdram, kMixer + 0x20, static_cast<uint32_t>(time));
    word(rdram, kMixer + 0x2c, random.chance(20) ? 0 : kUpdates);
    word(rdram, kMixer + 0x38, kStage);
    word(rdram, kMixer + 0x44, static_cast<uint32_t>(random.pick({22050, 22047, 11025, 32000})));
    word(rdram, kMixer + 0x48, static_cast<uint32_t>(random.pick({160, 160, 16, 1000})));
    word(rdram, kStage + 4, kPull);
    word(rdram, kStage + 8, kSet);
}
static std::vector<uint32_t> whole(uint8_t* rdram, Random& random, unsigned) {
    sound_system(rdram, random);
    if (random.chance(30)) word(rdram, kMixerPointer, 0);
    return {kMixer, random.next()};
}
static std::vector<uint32_t> microseconds(uint8_t* rdram, Random& random, unsigned) {
    sound_system(rdram, random);
    return {kMixer, random.chance(20) ? static_cast<uint32_t>(random.between(-50000, 50)) : random.below(4000000)};
}
static std::vector<uint32_t> voice(uint8_t* rdram, Random& random, unsigned) {
    sound_system(rdram, random);
    chain(rdram, kMixer + 0xc, kVoices + 0x80, 8, 5);
    return {kMixer, kVoices + 0x80 + 8 * random.below(5)};
}
static std::vector<uint32_t> update(uint8_t* rdram, Random& random, unsigned) {
    sound_system(rdram, random);
    return {kUpdates + 0x40};
}
static std::vector<uint32_t> frame(uint8_t* rdram, Random& random, unsigned) {
    sound_system(rdram, random);
    return {kCommands, kCount, 0x80200000u + random.below(0x4000) * 4,
            static_cast<uint32_t>(random.pick({0, 1, 160, 368, 367, 512, -16}))};
}
static std::vector<uint32_t> removal(uint8_t* rdram, Random& random, unsigned) {
    sound_system(rdram, random);
    word(rdram, kEmptied, random.chance(10));
    return {kMixer, kPlayers + 0x20 * random.below(5)};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    indirect = {{kDueNow, due_now}, {kPull, pull}, {kSet, set_stage}};
    int failed = 0;
    failed |= COMPARE_BODY(func_80080880, base, 100, whole, {});
    failed |= COMPARE_BODY(func_800798E4, base, 500, whole, {});
    failed |= COMPARE_BODY(func_8007991C, base, 500, whole, {});
    failed |= COMPARE_BODY(func_80079A98, base, 8000, microseconds, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80079AF0, base, 1000, voice, {});
    failed |= COMPARE_BODY(func_80079B28, base, 1000, whole, {});
    failed |= COMPARE_BODY(func_80079B88, base, 500, update, {});
    failed |= COMPARE_BODY(func_80079BA0, base, 500, update, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80079BD8, base, 4000, frame, {0x8007904du, 0x80079129u}, 1, kInteger);
    failed |= COMPARE_BODY(func_80080690, base, 1000, removal, {});
    return failed;
}
