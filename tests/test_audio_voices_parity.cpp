// USA audio library parity, voices: borrowing a microcode voice and the update
// records that change it, against the generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

#define CHANGES(X) X(80080270) X(80080300) X(80080390) X(80080430) X(800804C0) X(80080560) X(800805E0) X(80080780) \
    X(80080870)
#define DECLARE(name) PARITY_BODY(func_##name);
CHANGES(DECLARE)
DECLARE(80080040) DECLARE(80080128) DECLARE(80080730)

constexpr uint32_t kHeap = 0x80300000u, kMixer = kHeap, kSetup = kHeap + 0x60, kFound = kHeap + 0x70;
constexpr uint32_t kUpdates = kHeap + 0x100, kStages = kHeap + 0x200, kVoices = kHeap + 0x240, kNew = kHeap + 0x340;
constexpr uint32_t kChannels = kHeap + 0x400, kChannelSize = 0xe0, kVoiceSize = 28, kCount = 6;
constexpr uint32_t kNoRecords = kHeap + 0x80, kSet = 0x80070300u;

// Everything the audio code can have written before a service call.
static uint32_t heap_digest(uint8_t* rdram) {
    uint32_t hash = 1;
    for (uint32_t a = kHeap; a < kHeap + 0xa00; a += 4) hash = (hash ^ static_cast<uint32_t>(get_word(rdram, a))) * 16777619u;
    return hash;
}
static void service(const char* name, uint8_t* rdram, std::vector<uint32_t> arguments) {
    arguments.push_back(heap_digest(rdram));
    record(name, rdram, std::move(arguments));
}
static uint32_t get(uint8_t* rdram, uint32_t a) { return static_cast<uint32_t>(get_word(rdram, a)); }

extern "C" {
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
// The second record of a call can be missing while the first is there.
void func_80079BA0(uint8_t* rdram, recomp_context* ctx) {
    service("record", rdram, {});
    const uint32_t left = get(rdram, kNoRecords);
    ctx->r2 = left ? address(kUpdates + left * 32) : 0;
    if (!left) return;
    word(rdram, kNoRecords, left - 1);
    word(rdram, kUpdates + left * 32, 0);
}
void func_80079A98(uint8_t* rdram, recomp_context* ctx) {
    service("samples", rdram, {low(ctx->r4), low(ctx->r5)});
    ctx->r2 = address(reply(0x7fffffffu));
}
void func_80079AF0(uint8_t* rdram, recomp_context* ctx) { service("retire", rdram, {low(ctx->r4), low(ctx->r5)}); }
}
static void set_stage(uint8_t* rdram, recomp_context* ctx) {
    service("stage value", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    ctx->r2 = address(reply(100));
}

static void voices(uint8_t* rdram, Random& random) {
    for (uint32_t a = kHeap; a < kHeap + 0xa00; a += 4) word(rdram, a, random.next());
    uint32_t before[3] = {kMixer + 4, kMixer + 0xc, kMixer + 0x14};
    const unsigned in_use = random.pick({25, 80, 100});
    for (uint32_t a : before) word(rdram, a + 4, 0);
    for (uint32_t i = 0; i < kCount; ++i) {
        const uint32_t channel = kChannels + i * kChannelSize, voice = kVoices + i * kVoiceSize;
        const unsigned list = random.chance(in_use) ? 1 : random.pick({0, 2});
        word(rdram, before[list], channel);
        word(rdram, channel + 4, before[list]);
        before[list] = channel;
        word(rdram, channel + 8, voice);
        word(rdram, channel + 12, kStages + 12 * (i % 4));
        word(rdram, channel + 0xd8, random.chance(60) ? 0 : 512);
        word(rdram, voice + 8, channel);
        half(rdram, voice + 0x16, random.between(-2, 12));
    }
    for (uint32_t a : before) word(rdram, a, 0);
    if (random.chance(8)) word(rdram, kMixer + 0xc, 0);
    for (uint32_t i = 0; i < 4; ++i) word(rdram, kStages + 12 * i + 8, kSet);
    half(rdram, kSetup, random.between(-3, 13));
    word(rdram, kNoRecords, random.below(4));
}
static std::vector<uint32_t> search(uint8_t* rdram, Random& random, unsigned) {
    voices(rdram, random);
    return {kMixer, kFound, static_cast<uint32_t>(random.between(-3, 13)) ^ (random.chance(20) ? 0x50000u : 0u)};
}
static std::vector<uint32_t> borrow(uint8_t* rdram, Random& random, unsigned) {
    voices(rdram, random);
    word(rdram, kNoRecords, random.between(1, 3));  // the first record is not checked
    return {kMixer, kNew, kSetup};
}
static std::vector<uint32_t> change(uint8_t* rdram, Random& random, unsigned) {
    voices(rdram, random);
    const uint32_t voice = kVoices + random.below(kCount) * kVoiceSize;
    if (random.chance(20)) word(rdram, voice + 8, 0);
    return {kMixer, voice, random.next(), random.next(), random.next(), random.next(), random.next(), random.next()};
}
static std::vector<uint32_t> cents(uint8_t*, Random& random, unsigned index) {
    if (index < 8) return {static_cast<uint32_t>(index) - 4u};
    return {static_cast<uint32_t>(random.chance(80) ? random.between(-12700, 12700) : random.between(-200000, 200000))};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    indirect = {{kSet, set_stage}};
    int failed = 0;
    failed |= COMPARE_BODY(func_80080040, base, 4000, search, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80080128, base, 4000, borrow, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80080730, base, 4000, cents, {}, 1, kFloat);
    // An unsigned byte is tested for a negative value there.
    static const std::map<std::string, std::set<uint32_t>> unreachable = {{"func_800804C0", {0x8007f914u}},
                                                                          {"func_80080780", {0x8007fbc0u}}};
    const auto listed = [](const char* name) {
        const auto found = unreachable.find(name);
        return found == unreachable.end() ? std::set<uint32_t>{} : found->second;
    };
#define COMPARE(name) failed |= COMPARE_BODY(func_##name, base, 1000, change, listed("func_" #name));
    CHANGES(COMPARE)
    return failed;
}
