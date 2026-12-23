// USA audio library parity, common part: memory pool, lists, event queue and
// number readers, against the generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

#define BODIES(X) X(80076870) X(800768B0) X(80079890) X(800798C0) X(8007FCB0) X(8007FD5C) X(8007FDCC) X(8007FEF0) \
    X(8007FF7C) X(80078FE8) X(80079468) X(800794B8)
#define DECLARE(name) PARITY_BODY(func_##name);
BODIES(DECLARE)

constexpr uint32_t kHeap = 0x80300000u, kQueue = kHeap + 0x20, kItems = kHeap + 0x100, kEvent = kHeap + 0x400;
constexpr uint32_t kItemSize = 28, kItemCount = 8;

// Everything the audio code can have written before a service call.
static uint32_t heap_digest(uint8_t* rdram) {
    uint32_t hash = 1;
    for (uint32_t a = kHeap; a < kHeap + 0x600; a += 4) hash = (hash ^ static_cast<uint32_t>(get_word(rdram, a))) * 16777619u;
    return hash;
}

extern "C" {
void osSetIntMask_recomp(uint8_t* rdram, recomp_context* ctx) {
    record("interrupt mask", rdram, {low(ctx->r4), heap_digest(rdram)});
    ctx->r2 = address(reply(0x3fffffu) + 2);
}
void func_80086990(uint8_t* rdram, recomp_context* ctx) {
    record("copy", rdram, {low(ctx->r6), heap_digest(rdram)});
    for (uint32_t i = 0; i < low(ctx->r6); ++i) byte(rdram, low(ctx->r5) + i, MEM_BU(static_cast<int>(i), ctx->r4));
}
}

static std::vector<uint32_t> pool_start(uint8_t* rdram, Random& random, unsigned) {
    for (uint32_t i = 0; i < 4; ++i) word(rdram, kHeap + i * 4, random.next());
    return {kHeap, 0x80200000u + random.below(64), random.next()};
}
static std::vector<uint32_t> pool_take(uint8_t* rdram, Random& random, unsigned) {
    const uint32_t start = 0x80200000u + random.below(64) * 16, size = random.below(4000);
    word(rdram, kHeap, start);
    word(rdram, kHeap + 4, start + random.below(size / 16 + 1) * 16);
    word(rdram, kHeap + 8, size);
    word(rdram, kHeap + 12, random.next());
    if (random.chance(10)) {  // exactly the rest
        word(rdram, kHeap + 8, 0x200);
        word(rdram, kHeap + 4, start + 0x100);
        return {1, 2, kHeap, 16, random.chance(50) ? 16u : 17u};
    }
    return {random.next(), random.next(), kHeap, random.below(40), random.below(120)};
}

// A free list and a waiting list over eight items in a random order.
static void queue(uint8_t* rdram, Random& random) {
    for (uint32_t a = kHeap; a < kEvent + 0x40; a += 4) word(rdram, a, random.next());
    uint32_t order[kItemCount];
    for (uint32_t i = 0; i < kItemCount; ++i) order[i] = i;
    for (uint32_t i = kItemCount - 1; i > 0; --i) std::swap(order[i], order[random.below(i + 1)]);
    const uint32_t waiting = random.below(kItemCount + 1);
    uint32_t at[2] = {kQueue, kQueue + 8};
    word(rdram, kQueue + 4, 0);
    word(rdram, kQueue + 12, 0);
    for (uint32_t i = 0; i < kItemCount; ++i) {
        const uint32_t item = kItems + order[i] * kItemSize;
        uint32_t& before = at[i < waiting];
        word(rdram, before, item);
        word(rdram, item + 4, before);
        before = item;
        word(rdram, item + 8, random.chance(30) ? 0 : random.below(1000));
        half(rdram, item + 12, random.between(-1, 4));
    }
    word(rdram, at[0], 0);
    word(rdram, at[1], 0);
}
static std::vector<uint32_t> drop(uint8_t* rdram, Random& random, unsigned) {
    queue(rdram, random);
    return {kQueue, static_cast<uint32_t>(random.between(-1, 4)) ^ (random.chance(20) ? 0x10000u : 0u)};
}
static std::vector<uint32_t> post(uint8_t* rdram, Random& random, unsigned) {
    queue(rdram, random);
    return {kQueue, kEvent, random.chance(20) ? 0x7fffffffu : random.chance(5) ? 0x7ffffffeu : random.below(3000)};
}
static std::vector<uint32_t> empty_queue(uint8_t* rdram, Random& random, unsigned) {
    queue(rdram, random);
    return {kQueue, kItems, static_cast<uint32_t>(random.between(-1, kItemCount))};
}
static std::vector<uint32_t> unlink_node(uint8_t* rdram, Random& random, unsigned) {
    queue(rdram, random);
    const uint32_t item = kItems + random.below(kItemCount) * kItemSize;
    if (random.chance(10)) word(rdram, item + 4, 0);
    return {item};
}
static std::vector<uint32_t> link(uint8_t* rdram, Random& random, unsigned) {
    queue(rdram, random);
    return {kEvent, kItems + random.below(kItemCount) * kItemSize};
}
static std::vector<uint32_t> reader(uint8_t* rdram, Random& random, unsigned) {
    for (uint32_t a = kHeap; a < kHeap + 0x80; ++a) byte(rdram, a, static_cast<int>(random.next()));
    word(rdram, kHeap + 8, kHeap + 0x20 + random.below(40));
    return {kHeap};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    int failed = 0;
    failed |= COMPARE_BODY(func_80076870, base, 1000, pool_start, {});
    failed |= COMPARE_BODY(func_800768B0, base, 4000, pool_take, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80079890, base, 2000, unlink_node, {});
    failed |= COMPARE_BODY(func_800798C0, base, 2000, link, {});
    failed |= COMPARE_BODY(func_8007FCB0, base, 4000, drop, {});
    failed |= COMPARE_BODY(func_8007FD5C, base, 1000, drop, {});
    // The place in the list is never null: see docs/audio-code-source.md.
    failed |= COMPARE_BODY(func_8007FDCC, base, 6000, post, {0x8007f261u, 0x8007f2d0u});
    failed |= COMPARE_BODY(func_8007FEF0, base, 2000, post, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_8007FF7C, base, 1000, empty_queue, {});
    failed |= COMPARE_BODY(func_80078FE8, base, 4000, reader, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80079468, base, 1000, reader, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_800794B8, base, 1000, reader, {}, 1, kInteger);
    return failed;
}
