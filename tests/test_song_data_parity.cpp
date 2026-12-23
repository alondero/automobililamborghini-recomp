// USA audio library parity, song and instrument data: file addresses and the
// MIDI track reader, against the generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

#define BODIES(X) X(80077030) X(80077228) X(80078FA0) X(80078FBC) X(80078FD8) X(80079034) X(800791B8) X(800792D8) \
    X(800793BC) X(80079410) X(800794E8)
#define DECLARE(name) PARITY_BODY(func_##name);
BODIES(DECLARE)

constexpr uint32_t kHeap = 0x80300000u, kTrack = kHeap, kEvent = kHeap + 0x20, kMarker = kHeap + 0x40;
constexpr uint32_t kData = kHeap + 0x100;

static uint32_t get(uint8_t* rdram, uint32_t a) { return static_cast<uint32_t>(get_word(rdram, a)); }
static uint32_t heap_digest(uint8_t* rdram) {
    uint32_t hash = 1;
    for (uint32_t a = kHeap; a < kHeap + 0x60; a += 4) hash = (hash ^ get(rdram, a)) * 16777619u;
    return hash;
}
static uint32_t next_byte(uint8_t* rdram, uint32_t track) {
    const uint32_t cursor = get(rdram, track + 8);
    word(rdram, track + 8, cursor + 1);
    return MEM_BU(0, address(cursor));
}

// The number readers of guest/audio_base.c, which has its own test.
extern "C" {
void func_80078FE8(uint8_t* rdram, recomp_context* ctx) {
    record("number", rdram, {low(ctx->r4), heap_digest(rdram)});
    uint32_t value = 0, read;
    do value = (value << 7) + ((read = next_byte(rdram, low(ctx->r4))) & 0x7f); while (read & 0x80);
    ctx->r2 = address(value);
}
void func_80079468(uint8_t* rdram, recomp_context* ctx) {
    record("32 bits", rdram, {low(ctx->r4), heap_digest(rdram)});
    uint32_t value = 0;
    for (int i = 0; i < 4; ++i) value = value << 8 | next_byte(rdram, low(ctx->r4));
    ctx->r2 = address(value);
}
void func_800794B8(uint8_t* rdram, recomp_context* ctx) {
    record("16 bits", rdram, {low(ctx->r4), heap_digest(rdram)});
    uint32_t value = next_byte(rdram, low(ctx->r4)) << 8;
    value |= next_byte(rdram, low(ctx->r4));
    ctx->r2 = address(static_cast<uint32_t>(static_cast<int16_t>(value)));
}
}

static void fill(uint8_t* rdram, Random& random, uint32_t size) {
    for (uint32_t a = kHeap; a < kHeap + size; a += 4) word(rdram, a, random.next());
}
static std::vector<uint32_t> instrument(uint8_t* rdram, Random& random, unsigned) {
    fill(rdram, random, 0x400);
    byte(rdram, kHeap + 3, random.chance(10));
    half(rdram, kHeap + 14, random.between(-1, 6));
    for (uint32_t i = 0; i < 6; ++i) word(rdram, kHeap + 16 + i * 4, 0x100 + 16 * random.below(8));
    for (uint32_t i = 0; i < 8; ++i) {
        word(rdram, kHeap + 0x100 + i * 16 + 8, 0x200 + 32 * random.below(6));
        byte(rdram, kHeap + 0x100 + i * 16 + 14, random.chance(20));
        const uint32_t wave = kHeap + 0x200 + i * 32;
        byte(rdram, wave + 8, random.between(0, 2));
        byte(rdram, wave + 9, random.chance(20));
        if (random.chance(50)) word(rdram, wave + 12, 0);
    }
    return {kHeap, kHeap, random.next(), 0x00300000u + random.below(100000)};
}
static std::vector<uint32_t> song_file(uint8_t* rdram, Random& random, unsigned) {
    fill(rdram, random, 0x100);
    half(rdram, kHeap + 2, random.between(-1, 20));
    return {kHeap, random.next()};
}

// A track with every kind of event the reader tells apart, then its end.
static void track(uint8_t* rdram, Random& random, unsigned events, bool first_known = false) {
    fill(rdram, random, 0x800);
    uint32_t at = kData;
    const auto put = [&](uint32_t value) { byte(rdram, at++, static_cast<int>(value)); };
    bool status = random.chance(50);
    for (unsigned i = 0; i < events; ++i) {
        if (random.chance(20)) put(0x80 + random.below(128));
        if (random.chance(10)) put(0x80 + random.below(3));
        put(random.below(random.chance(50) ? 128 : 2));
        // An unknown first event would leave the caller's record unset.
        const unsigned kind = i == 0 && first_known ? 2 : random.below(10);
        if (kind == 0) {
            for (uint32_t value : {0xffu, 0x51u, 3u, random.below(16), random.below(256), random.below(256)}) put(value);
            status = false;
        } else if (kind == 1) {
            put(0xff);
            put(random.below(0x2f));    // not known: the event stays as it was
            status = false;
        } else {
            if (!status || random.chance(40)) put(0x80 + random.below(0x70));
            put(random.below(128));
            put(random.below(128));
            status = true;
        }
    }
    for (uint32_t value : {5u, 0xffu, 0x2fu, 0u}) put(value);
    word(rdram, kTrack, kData);
    word(rdram, kTrack + 4, kData);
    word(rdram, kTrack + 8, kData);
    word(rdram, kTrack + 12, random.below(1000));
    word(rdram, kTrack + 16, at - kData);
    half(rdram, kTrack + 0x18, random.pick({48, 96, 120, 240, 480, 1, -96}));
    half(rdram, kTrack + 0x1a, random.pick({0, 0x90, 0xb3, 0xc1, 0xd2, 0xe4}));
}
static std::vector<uint32_t> next_event(uint8_t* rdram, Random& random, unsigned) {
    track(rdram, random, random.below(3));
    return {kTrack, kEvent};
}
static std::vector<uint32_t> marker(uint8_t* rdram, Random& random, unsigned) {
    track(rdram, random, random.below(30), true);
    return {kTrack, kMarker, random.chance(10) ? 0 : random.below(random.chance(50) ? 200 : 3000)};
}
static std::vector<uint32_t> peek(uint8_t* rdram, Random& random, unsigned) {
    track(rdram, random, 3);
    if (random.chance(40)) word(rdram, kTrack + 8, kData + get(rdram, kTrack + 16) + random.between(-1, 1));
    return {kTrack, kEvent};
}
static std::vector<uint32_t> seconds(uint8_t* rdram, Random& random, unsigned) {
    track(rdram, random, 0);
    // The oracle converts results within 31 bits only: see docs/audio-code-source.md.
    const float value = random.chance(80) ? random.range(-2.0f, 600.0f) : random.range(-3000.0f, 3000.0f);
    const uint32_t tempo = random.chance(80) ? 1000 + random.below(900000) : 0x80000000u + random.next() / 2;
    return {kTrack, bits(value), tempo};
}
static std::vector<uint32_t> tick_time(uint8_t* rdram, Random& random, unsigned) {
    track(rdram, random, 0);
    return {kTrack, random.chance(80) ? random.below(200000) : random.next(),
            random.chance(80) ? 200000 + random.below(900000) : random.next()};
}
static std::vector<uint32_t> open_file(uint8_t* rdram, Random& random, unsigned) {
    fill(rdram, random, 0x200);
    const unsigned fault = random.below(10);
    word(rdram, kData, 0x4d546864u + (fault == 0));
    word(rdram, kData + 4, 6);
    half(rdram, kData + 8, fault == 1 ? random.pick({1, 2, -1}) : 0);
    half(rdram, kData + 10, fault == 2 ? random.pick({0, 2, 257}) : 1);
    half(rdram, kData + 12, fault == 3 ? -6360 : random.between(1, 960));
    half(rdram, kData + 14, 0x4d54);
    half(rdram, kData + 16, 0x726b - (fault == 4));
    return {kTrack, kData, random.next()};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    int failed = 0;
    failed |= COMPARE_BODY(func_80077030, base, 4000, instrument, {});
    failed |= COMPARE_BODY(func_80077228, base, 1000, song_file, {});
    failed |= COMPARE_BODY(func_80078FA0, base, 500, marker, {});
    failed |= COMPARE_BODY(func_80078FBC, base, 500, marker, {});
    failed |= COMPARE_BODY(func_80078FD8, base, 500, marker, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80079034, base, 6000, next_event, {});
    failed |= COMPARE_BODY(func_800791B8, base, 4000, marker, {});
    failed |= COMPARE_BODY(func_800792D8, base, 6000, seconds, {0x80078748u, 0x8007877cu, 0x8007877du}, 1, kInteger);
    failed |= COMPARE_BODY(func_800793BC, base, 4000, tick_time, {}, 1, kFloat);
    failed |= COMPARE_BODY(func_80079410, base, 2000, peek, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_800794E8, base, 2000, open_file, {});
    return failed;
}
