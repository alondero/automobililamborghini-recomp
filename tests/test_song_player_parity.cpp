// USA audio library parity, song player: its event handler, the MIDI messages,
// notes and channels, and the calls the game makes, against the generated ROM
// oracles.
#include "race_core_parity.h"
using namespace parity;

#define POSTS(X) X(800795C0) X(80079600) X(80079640) X(80079680) X(800796C0) X(800796F0)
#define DECLARE(name) PARITY_BODY(func_##name);
POSTS(DECLARE)
DECLARE(80077660) DECLARE(800776B4) DECLARE(80077734) DECLARE(800777F0) DECLARE(80077814) DECLARE(8007789C)
DECLARE(800779C8) DECLARE(80077A70) DECLARE(80077AE0) DECLARE(80077BBC) DECLARE(80077C34) DECLARE(80077C7C)
DECLARE(80077CF0) DECLARE(80077D60) DECLARE(80077E5C) DECLARE(8007867C) DECLARE(80078CA0) DECLARE(80078DA4)
DECLARE(80078E14)

constexpr uint32_t kHeap = 0x80300000u, kHeapSize = 0xd00, kPlayer = kHeap, kSetup = kHeap + 0xa0;
constexpr uint32_t kEvent = kHeap + 0xc0, kTrack = kHeap + 0xe0, kMarkers = kHeap + 0x100, kSeed = kHeap + 0x130;
constexpr uint32_t kNotes = kHeap + 0x140, kNoteSize = 56, kNoteCount = 8;
constexpr uint32_t kChannels = kHeap + 0x300, kChannelCount = 16;
constexpr uint32_t kItems = kHeap + 0x420, kItemSize = 28, kItemCount = 10;
constexpr uint32_t kBanks = kHeap + 0x540, kInstruments = kHeap + 0x5c0, kInstrumentSize = 0x40, kInstrumentCount = 5;
constexpr uint32_t kSounds = kHeap + 0x700, kRanges = kHeap + 0x800, kEnvelopes = kHeap + 0x900, kMemory = kHeap + 0x980;
constexpr uint32_t kStart = 0x80070100u, kChange = 0x80070200u, kEnd = 0x80070300u;

static uint32_t get(uint8_t* rdram, uint32_t a) { return static_cast<uint32_t>(get_word(rdram, a)); }
static uint32_t get_byte(uint8_t* rdram, uint32_t a) { return MEM_BU(0, address(a)); }
// Everything the audio code can have written before a service call.
static uint32_t heap_digest(uint8_t* rdram) {
    uint32_t hash = 1;
    for (uint32_t a = kHeap; a < kHeap + kHeapSize; a += 4) hash = (hash ^ get(rdram, a)) * 16777619u;
    return hash;
}
static void service(const char* name, uint8_t* rdram, std::vector<uint32_t> arguments) {
    arguments.push_back(heap_digest(rdram));
    record(name, rdram, std::move(arguments));
}
static uint32_t voice(uint32_t note) { return kNotes + note * kNoteSize + 4; }
static constexpr int kControls[] = {7, 7, 10, 16, 64, 64, 64, 91, 93, 6, 8, 27, 28, 65, 92};

// A message a track can hold: status, then two values.
static void message(uint8_t* rdram, uint32_t at, uint32_t choice) {
    static constexpr uint32_t kinds[] = {0x80, 0x90, 0x90, 0x90, 0x90, 0xa0, 0xb0, 0xb0, 0xb0, 0xb0, 0xc0, 0xd0, 0xe0, 0xe0, 0xf0, 0x80};
    uint32_t kind = kinds[choice % 16];
    // A program change needs a bank, as the game sets one before it plays.
    if (kind == 0xc0 && !get(rdram, kPlayer + 0x20)) kind = 0xd0;
    uint32_t first = (choice >> 8) % 128, second = (choice >> 16) % 128;
    if (kind == 0xb0 && (choice >> 5) % 4) first = static_cast<uint32_t>(kControls[first % 15]);
    if (kind == 0x90 && (choice >> 5) % 8 == 0) second = 0;
    if ((kind == 0x80 || kind == 0xa0) && (choice >> 5) % 4) first = 60 + first % 4;
    if (kind == 0xc0) first %= 8;
    byte(rdram, at, static_cast<int>(kind | (choice >> 24) % 4));
    byte(rdram, at + 1, static_cast<int>(first));
    byte(rdram, at + 2, static_cast<int>(second));
}
static void tempo(uint8_t* rdram, uint32_t at, uint32_t choice) {
    byte(rdram, at, choice % 16 == 0 ? 0xfe : 0xff);
    byte(rdram, at + 1, (choice >> 4) % 8 == 0 ? 0x52 : 0x51);
    byte(rdram, at + 2, 3);
    byte(rdram, at + 3, static_cast<int>((choice >> 8) & 0x0f));
    byte(rdram, at + 4, static_cast<int>(choice >> 12));
    byte(rdram, at + 5, static_cast<int>(choice >> 20));
}
static void event(uint8_t* rdram, uint32_t at, int type, uint32_t choice) {
    half(rdram, at, type);
    for (uint32_t i = 4; i < 16; i += 4) word(rdram, at + i, choice * (i + 1));
    const uint32_t note = choice % kNoteCount;
    switch (type) {
    case 2: message(rdram, at + 8, choice); break;
    case 5: word(rdram, at + 4, voice(note)); break;
    case 6:
        word(rdram, at + 4, voice(note));
        word(rdram, at + 8, (choice >> 4) % 90000);
        byte(rdram, at + 12, static_cast<int>((choice >> 20) % 128));
        break;
    case 7: tempo(rdram, at + 8, choice); break;
    case 11:
        word(rdram, at + 4, kMarkers);
        word(rdram, at + 8, kMarkers + 16);
        word(rdram, at + 12, choice % 4 - 1);
        break;
    case 12: byte(rdram, at + 4, static_cast<int>((choice >> 4) % kChannelCount)); break;
    case 13: word(rdram, at + 4, choice % 4 ? kTrack : 0); break;
    case 14: word(rdram, at + 4, kBanks + 0x40 * (choice % 2)); break;
    case 22: case 23:
        word(rdram, at + 4, voice(note) - 4);
        byte(rdram, at + 12, static_cast<int>((choice >> 4) % 4));
        break;
    }
}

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
void func_800768B0(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t size = stacked(rdram, ctx, 0x10);
    service("allocate", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), size});
    ctx->r2 = address(size == 16 ? kChannels : size == 56 ? kNotes : kMemory + 16 * reply(8));
}
// An event lies on the caller's stack, where unused fields hold anything.
void func_8007FDCC(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t from = low(ctx->r5);
    const int type = get_half(rdram, from);
    std::vector<uint32_t> seen{low(ctx->r4), low(ctx->r6), static_cast<uint32_t>(type)};
    if (type == 5 || type == 6 || type == 11 || type == 13 || type == 14 || type == 22 || type == 23) seen.push_back(get(rdram, from + 4));
    if (type == 6 || type == 11 || type == 22 || type == 23) seen.push_back(get(rdram, from + 8));
    if (type == 6 || type == 23) seen.push_back(get_byte(rdram, from + 12));
    if (type == 10) seen.push_back(static_cast<uint32_t>(get_half(rdram, from + 4)));
    if (type == 11) seen.push_back(get(rdram, from + 12));
    service("post", rdram, seen);
}
void func_8007FEF0(uint8_t* rdram, recomp_context* ctx) {
    service("next event", rdram, {low(ctx->r4), low(ctx->r5), get(rdram, kSeed)});
    const uint32_t choice = reply(0x40000000u) * 2654435761u;
    event(rdram, low(ctx->r5), static_cast<int>((choice >> 24) % 26) - 1, choice ^ choice >> 13);
    ctx->r2 = choice % 5 == 0 ? address(1 + (choice >> 8) % 20000) : 0;
}
void func_80079034(uint8_t* rdram, recomp_context* ctx) {
    service("track event", rdram, {low(ctx->r4), get(rdram, kSeed)});
    static constexpr int types[] = {1, 1, 1, 1, 1, 3, 4, 2};
    const uint32_t at = low(ctx->r5), choice = reply(0x40000000u) * 2654435761u;
    const int type = types[choice >> 29];
    half(rdram, at, type);
    word(rdram, at + 4, choice);
    if (type == 3) tempo(rdram, at + 8, choice);
    else message(rdram, at + 8, choice);
}
void func_80079410(uint8_t* rdram, recomp_context* ctx) {
    service("ticks to go", rdram, {low(ctx->r4), get(rdram, kSeed)});
    word(rdram, low(ctx->r5), reply(500));
    ctx->r2 = address(reply(11) != 0);
}
void func_80078FD8(uint8_t* rdram, recomp_context* ctx) {
    service("ticks so far", rdram, {low(ctx->r4)});
    ctx->r2 = address(reply(2000));
}
void func_80080730(uint8_t* rdram, recomp_context* ctx) {
    service("ratio", rdram, {low(ctx->r4)});
    ctx->f0.fl = std::pow(1.0005778f, static_cast<float>(static_cast<int32_t>(ctx->r4)));
}
#define CALL(name, title, count) \
    void name(uint8_t* rdram, recomp_context* ctx) { \
        std::vector<uint32_t> seen{low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)}; \
        for (int i = 4; i < (count); ++i) seen.push_back(stacked(rdram, ctx, i * 4)); \
        seen.resize(count); \
        service(title, rdram, seen); \
    }
CALL(func_8007FCB0, "drop events", 2)
CALL(func_8007FF7C, "queue", 3)
CALL(func_8007FFF0, "add player", 2)
CALL(func_80078FBC, "go to marker", 2)
CALL(func_80080300, "pan", 3)
CALL(func_80080390, "volume", 4)
CALL(func_80080430, "pitch", 3)
CALL(func_800804C0, "echo", 3)
CALL(func_80080560, "stop voice", 2)
CALL(func_800805E0, "return voice", 2)
CALL(func_80080780, "start voice", 8)
CALL(func_80080870, "priority", 3)
void func_80080128(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t setup = low(ctx->r6);
    service("borrow voice", rdram, {low(ctx->r4), low(ctx->r5), static_cast<uint32_t>(get_half(rdram, setup)),
                                    static_cast<uint32_t>(get_half(rdram, setup + 2)), get_byte(rdram, setup + 4)});
    ctx->r2 = address(reply(2));
}
}
static void start_wobble(uint8_t* rdram, recomp_context* ctx) {
    service("start wobble", rdram, {get(rdram, low(ctx->r5)), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10),
                                    stacked(rdram, ctx, 0x14)});
    word(rdram, low(ctx->r4), reply(0x7fffffffu));
    floating(rdram, low(ctx->r5), static_cast<float>(static_cast<int>(reply(3000)) - 200) / 10.0f);
    ctx->r2 = reply(3) ? address(1000 + reply(30000)) : 0;
}
static void change_wobble(uint8_t* rdram, recomp_context* ctx) {
    service("change wobble", rdram, {low(ctx->r4)});
    floating(rdram, low(ctx->r5), static_cast<float>(static_cast<int>(reply(3000)) - 200) / 10.0f);
    ctx->r2 = address(reply(30000));
}
static void end_wobble(uint8_t* rdram, recomp_context* ctx) { service("end wobble", rdram, {low(ctx->r4)}); }

static void song(uint8_t* rdram, Random& random) {
    for (uint32_t a = kHeap; a < kHeap + kHeapSize; a += 4) word(rdram, a, random.next());
    word(rdram, 0x8008d0f0u, 0x80200000u + random.below(1000) * 4);
    word(rdram, kPlayer + 0x18, random.chance(85) ? kTrack : 0);
    word(rdram, kPlayer + 0x1c, random.below(5000000));
    word(rdram, kPlayer + 0x20, random.chance(85) ? kBanks : 0);
    word(rdram, kPlayer + 0x24, random.below(2000));
    word(rdram, kPlayer + 0x2c, random.chance(70) ? 1 : random.pick({0, 2, 2}));
    half(rdram, kPlayer + 0x32, random.chance(90) ? random.between(0, 32767) : random.between(-32768, -1));
    byte(rdram, kPlayer + 0x34, kChannelCount);
    word(rdram, kPlayer + 0x5c, 16000);
    word(rdram, kPlayer + 0x60, kChannels);
    word(rdram, kPlayer + 0x70, random.chance(85) ? kStart : 0);
    word(rdram, kPlayer + 0x74, kChange);
    word(rdram, kPlayer + 0x78, kEnd);
    word(rdram, kPlayer + 0x7c, kMarkers);
    word(rdram, kPlayer + 0x80, kMarkers + 16);
    word(rdram, kPlayer + 0x84, static_cast<uint32_t>(random.pick({0, 0, -1, 1, 5})));
    word(rdram, kMarkers + 16 + 8, random.below(2500));
    floating(rdram, kTrack + 0x14, 1.0f / static_cast<float>(random.pick({48, 96, 480, 1})));

    for (uint32_t i = 0; i <= kChannelCount; ++i) {
        const uint32_t channel = kChannels + i * 16;
        word(rdram, channel, kInstruments + kInstrumentSize * random.below(kInstrumentCount));
        half(rdram, channel + 4, random.pick({200, 200, 1200, 0, -200}));
        for (uint32_t j = 6; j < 12; ++j) byte(rdram, channel + j, random.between(0, 127));
        floating(rdram, channel + 12, random.range(0.5f, 2.0f));
    }
    // Two banks; the second begins with missing instruments and knows no program.
    for (uint32_t i = 0; i < 2; ++i) {
        const uint32_t bank = kBanks + i * 0x40;
        half(rdram, bank, i ? 0 : random.between(3, 8));
        word(rdram, bank + 8, random.chance(50) ? 0 : kInstruments + kInstrumentSize);
        for (uint32_t j = 0; j < 8; ++j)
            word(rdram, bank + 12 + j * 4, i && j < 3 ? 0 : kInstruments + kInstrumentSize * random.below(kInstrumentCount));
    }
    for (uint32_t i = 0; i < kInstrumentCount; ++i) {
        const uint32_t instrument = kInstruments + i * kInstrumentSize;
        for (uint32_t j : {4u, 8u}) if (random.chance(40)) byte(rdram, instrument + j, 0);
        half(rdram, instrument + 12, 200);
        half(rdram, instrument + 14, random.chance(10) ? random.between(-1, 0) : random.between(1, 12));
        for (uint32_t j = 0; j < 12; ++j) word(rdram, instrument + 16 + j * 4, kSounds + 16 * j);
    }
    // Sounds sorted by key and then by velocity, with gaps.
    for (uint32_t i = 0; i < 12; ++i) {
        const uint32_t sound = kSounds + i * 16, range = kRanges + i * 8;
        const int low_key = static_cast<int>(i / 2) * 22, split = 60;
        word(rdram, sound, kEnvelopes + 16 * random.below(8));
        word(rdram, sound + 4, range);
        byte(rdram, sound + 12, random.between(0, 127));
        byte(rdram, sound + 13, random.between(0, 127));
        byte(rdram, range, i % 2 ? split + random.between(1, 8) : random.between(0, 4));
        byte(rdram, range + 1, i % 2 ? 127 - random.between(0, 8) : split);
        byte(rdram, range + 2, low_key + random.between(0, 3));
        byte(rdram, range + 3, low_key + random.between(17, 21));
        byte(rdram, range + 4, random.between(0, 127));
    }
    for (uint32_t i = 0; i < 8; ++i) {
        const uint32_t envelope = kEnvelopes + i * 16;
        word(rdram, envelope, random.below(200000));
        word(rdram, envelope + 4, random.below(200000));
        word(rdram, envelope + 8, random.below(200000));
        byte(rdram, envelope + 12, random.between(0, 127));
        byte(rdram, envelope + 13, random.between(0, 127));
    }

    const uint32_t playing = random.pick({0, 3, 6, 6, static_cast<int>(kNoteCount)}), shift = random.below(kNoteCount);
    uint32_t last = 0;
    word(rdram, kPlayer + 0x64, 0);
    word(rdram, kPlayer + 0x6c, 0);
    for (uint32_t i = 0; i < kNoteCount; ++i) {
        const uint32_t note = kNotes + ((i * 3 + shift) % kNoteCount) * kNoteSize;
        word(rdram, note + 20, note);
        word(rdram, note + 32, kSounds + 16 * random.below(12));
        word(rdram, note + 36, static_cast<uint32_t>(get_word(rdram, kPlayer + 0x1c) + random.between(-3000, 9000)));
        floating(rdram, note + 40, random.range(0.5f, 2.0f));
        floating(rdram, note + 44, random.range(0.5f, 2.0f));
        byte(rdram, note + 48, random.between(0, 127));
        byte(rdram, note + 49, random.between(0, 3));
        byte(rdram, note + 50, random.between(60, 63));
        byte(rdram, note + 51, random.between(0, 127));
        byte(rdram, note + 52, random.pick({0, 1, 3}));
        byte(rdram, note + 53, random.pick({0, 0, 2, 2, 3, 4}));
        byte(rdram, note + 54, random.between(0, 127));
        byte(rdram, note + 55, random.between(0, 3));
        word(rdram, note, 0);
        if (i < playing) {
            word(rdram, last ? last : kPlayer + 0x64, note);
            last = note;
        } else {
            word(rdram, note, get(rdram, kPlayer + 0x6c));
            word(rdram, kPlayer + 0x6c, note);
        }
    }
    word(rdram, kPlayer + 0x68, last);

    uint32_t before[2] = {kPlayer + 0x48, kPlayer + 0x50};
    for (uint32_t& at : before) word(rdram, at + 4, 0);
    const unsigned waiting = random.pick({0, 60, 95});
    for (uint32_t i = 0; i < kItemCount; ++i) {
        const uint32_t item = kItems + ((i * 3) % kItemCount) * kItemSize;
        uint32_t& at = before[random.chance(waiting)];
        event(rdram, item + 12, random.pick({5, 5, 6, 6, 22, 22, 23, 23, 2, 9}), random.next());
        word(rdram, at, item);
        word(rdram, item + 4, at);
        at = item;
        word(rdram, item + 8, random.below(20000));
    }
    for (uint32_t at : before) word(rdram, at, 0);
}
static std::vector<uint32_t> handler(uint8_t* rdram, Random& random, unsigned index) {
    song(rdram, random);
    event(rdram, kPlayer + 0x38, index < 52 ? static_cast<int>(index % 26) - 1 : random.between(-1, 24), random.next());
    return {kPlayer};
}
static std::vector<uint32_t> midi(uint8_t* rdram, Random& random, unsigned) {
    song(rdram, random);
    word(rdram, kPlayer + 0x20, kBanks);
    message(rdram, kEvent + 8, random.next());
    return {kEvent, kPlayer};
}
static std::vector<uint32_t> tempo_event(uint8_t* rdram, Random& random, unsigned) {
    song(rdram, random);
    tempo(rdram, kEvent + 8, random.next());
    return {kEvent, kPlayer};
}
static std::vector<uint32_t> with_note(uint8_t* rdram, Random& random, unsigned) {
    song(rdram, random);
    return {voice(random.below(kNoteCount)) - 4, kPlayer};
}
static std::vector<uint32_t> note_time(uint8_t* rdram, Random& random, unsigned) {
    song(rdram, random);
    return {kNotes, static_cast<uint32_t>(get_word(rdram, kNotes + 36) + random.pick({0, 1, -1, -500, 7000}))};
}
static std::vector<uint32_t> player_note(uint8_t* rdram, Random& random, unsigned) {
    song(rdram, random);
    const uint32_t note = random.below(kNoteCount);
    byte(rdram, kNotes + note * kNoteSize + 55, random.between(1, 3));
    return {kPlayer, voice(note) - 4};
}
static std::vector<uint32_t> player_voice(uint8_t* rdram, Random& random, unsigned) {
    song(rdram, random);
    return {kPlayer, voice(random.below(kNoteCount)), random.below(60000)};
}
static std::vector<uint32_t> key(uint8_t* rdram, Random& random, unsigned) {
    song(rdram, random);
    const uint32_t extra = random.chance(10) ? 0x100 : 0;
    return {kPlayer, random.between(59, 63) + extra, random.below(4) + extra, random.below(16) + extra};
}
static std::vector<uint32_t> key_sound(uint8_t* rdram, Random& random, unsigned) {
    song(rdram, random);
    return {kPlayer, random.below(128), random.below(128), random.below(16)};
}
static std::vector<uint32_t> program(uint8_t* rdram, Random& random, unsigned) {
    song(rdram, random);
    return {kPlayer, kInstruments + kInstrumentSize * random.below(kInstrumentCount), random.below(16)};
}
static std::vector<uint32_t> channel(uint8_t* rdram, Random& random, unsigned) {
    song(rdram, random);
    return {kPlayer, random.below(16)};
}
static std::vector<uint32_t> bank(uint8_t* rdram, Random& random, unsigned) {
    song(rdram, random);
    byte(rdram, kPlayer + 0x34, random.pick({0, 1, 10, 16}));
    return {kPlayer, kBanks + 0x40 * random.below(2)};
}
static std::vector<uint32_t> setup(uint8_t* rdram, Random& random, unsigned) {
    song(rdram, random);
    word(rdram, kSetup, random.below(kNoteCount + 1));
    word(rdram, kSetup + 4, random.below(64));
    byte(rdram, kSetup + 8, random.between(0, 16));
    return {kPlayer, kSetup};
}
static std::vector<uint32_t> post(uint8_t* rdram, Random& random, unsigned) {
    song(rdram, random);
    return {kPlayer, random.next(), random.next(), random.next()};
}

// The original takes the player in s1.
template <Body body> static void player_in_s1(uint8_t* rdram, recomp_context* ctx) {
    ctx->r17 = ctx->r5;
    ctx->r5 = 0;
    body(rdram, ctx);
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    indirect = {{kStart, start_wobble}, {kChange, change_wobble}, {kEnd, end_wobble}};
    int failed = 0;
    failed |= COMPARE_BODY(func_80077660, base, 1000, program, {});
    failed |= COMPARE_BODY(func_800776B4, base, 500, channel, {});
    failed |= COMPARE_BODY(func_80077734, base, 1000, bank, {});
    failed |= COMPARE_BODY(func_80078DA4, base, 500, bank, {});
    failed |= COMPARE_BODY(func_800777F0, base, 1000, note_time, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80077814, base, 3000, with_note, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80077C34, base, 2000, with_note, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_8007789C, base, 2000, player_voice, {});
    failed |= COMPARE_BODY(func_800779C8, base, 4000, player_voice, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80077A70, base, 2000, player_voice, {});
    failed |= COMPARE_BODY(func_80077C7C, base, 3000, key, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80077CF0, base, 2000, key, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80077D60, base, 6000, key_sound, {0x8007719cu}, 1, kInteger);
    failed |= COMPARE_BODY(func_80078CA0, base, 4000, player_note, {});
    failed |= COMPARE_BODY(func_80077AE0, base, 4000, player_voice, {});
    failed |= COMPARE_BODY(func_80077BBC, base, 1000, tempo_event, {});
    failed |= compare("func_80077E5C", player_in_s1<func_80077E5C>, player_in_s1<func_80077E5C_reference>, base, 16000, midi,
                      {0x80077450u, 0x8007747cu, 0x8007747du});
    failed |= COMPARE_BODY(func_8007867C, base, 12000, handler, {0x80077ca4u, 0x80077cd0u, 0x80077cd1u}, 1, kInteger);
    failed |= COMPARE_BODY(func_80078E14, base, 1000, setup, {});
#define COMPARE(name) failed |= COMPARE_BODY(func_##name, base, 300, post, {});
    POSTS(COMPARE)
    return failed;
}
