// USA Controller Pak file parity against the generated ROM oracles. The Pak
// driver is a stand-in whose results come from the fixture.
#include "race_core_parity.h"
using namespace parity;

#define BODIES(X) X(80069710) X(80069E7C) X(80069ED8) X(80069F44) X(8006A05C) X(8006A0D4) X(8006A22C) X(8006A4BC) X(8006A684)
#define DECLARE(name) PARITY_BODY(func_##name);
BODIES(DECLARE)

constexpr uint32_t kThePak = 0x80110f50u, kSeed = 0x80301100u;
// The fixture's Paks: results of a first look, an opening and a motor by port,
// the mask of ports, the notes present, and the reads that fail before one works.
constexpr uint32_t kProbe = 0x80301200u, kOpen = 0x80301210u, kMotor = 0x80301220u, kMask = 0x80301230u;
constexpr uint32_t kNotes = 0x80301240u, kAllowed = 0x80301244u, kFailures = 0x80301248u;
constexpr uint32_t kText = 0x80302000u, kExtension = 0x80302100u, kOut = 0x80302200u, kData = 0x80303000u;

static uint32_t guest_word(uint8_t* rdram, uint32_t a) { return static_cast<uint32_t>(get_word(rdram, a)); }
static bool on_stack(uint32_t a) { return a >= 0x807f0000u && a < 0x80800000u; }
static uint32_t result(uint8_t* rdram, uint32_t table, uint32_t port) { return guest_word(rdram, table + (port & 3) * 4); }

// Adds what every driver call can see beyond the shared state.
static void driver(const char* name, uint8_t* rdram, std::vector<uint32_t> arguments) {
    uint32_t hash = 0;
    for (uint32_t a = 0x80110f08u; a < 0x80110f50u; a += 4) hash = (hash ^ guest_word(rdram, a)) * 16777619u;
    arguments.insert(arguments.end(), {hash, guest_word(rdram, 0x8008c1d0u), guest_word(rdram, 0x80112650u),
                                       guest_word(rdram, kSeed)});
    record(name, rdram, arguments);
}
// A name in the caller's buffer counts by its letters, any other by its address.
static void add_text(uint8_t* rdram, std::vector<uint32_t>& arguments, uint32_t a, uint32_t length) {
    if (!on_stack(a)) { arguments.push_back(a); return; }
    for (uint32_t i = 0; i < length; ++i) arguments.push_back(static_cast<uint32_t>(MEM_BU(0, address(a + i))));
}
static void answer(recomp_context* ctx, uint32_t limit) {
    ctx->r2 = static_cast<gpr>(reply(3) == 0 ? 0 : reply(limit));
}
static uint32_t extra_text(uint8_t* rdram, recomp_context* ctx, std::vector<uint32_t>& arguments) {
    add_text(rdram, arguments, low(ctx->r7), 16);
    add_text(rdram, arguments, stacked(rdram, ctx, 0x10), 4);
    return stacked(rdram, ctx, 0x14);
}

extern "C" {
void osCreateMesgQueue_recomp(uint8_t* rdram, recomp_context* ctx) {
    driver("queue", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
}
void osSetEventMesg_recomp(uint8_t* rdram, recomp_context* ctx) {
    driver("event", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
}
void func_8007A170(uint8_t* rdram, recomp_context* ctx) {
    driver("start", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
}
void func_8007A530(uint8_t* rdram, recomp_context* ctx) {
    driver("mask", rdram, {low(ctx->r4)});
    byte(rdram, low(ctx->r5), static_cast<int>(guest_word(rdram, kMask)));
}
void func_8007A8A0(uint8_t* rdram, recomp_context* ctx) {
    driver("open pak", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    ctx->r2 = address(result(rdram, low(ctx->r5) == kThePak ? kOpen : kProbe, low(ctx->r6)));
}
void func_8007AF60(uint8_t* rdram, recomp_context* ctx) {
    driver("open motor", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    ctx->r2 = address(result(rdram, kMotor, low(ctx->r6)));
}
void func_8006A82C(uint8_t* rdram, recomp_context* ctx) { driver("motor off", rdram, {low(ctx->r4)}); }
void func_8007B130(uint8_t* rdram, recomp_context* ctx) {
    driver("label", rdram, {low(ctx->r4), low(ctx->r5)});
    const uint32_t length = reply(33);
    for (uint32_t i = 0; i < length; ++i) byte(rdram, low(ctx->r5) + i, static_cast<int>(16 + i));
    word(rdram, low(ctx->r6), length);
    ctx->r2 = 0;
}
void func_8007B1F0(uint8_t* rdram, recomp_context* ctx) {
    driver("count", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    word(rdram, low(ctx->r5), guest_word(rdram, kAllowed));
    word(rdram, low(ctx->r6), static_cast<uint32_t>(__builtin_popcount(guest_word(rdram, kNotes))));
    ctx->r2 = 0;
}
void func_8007B340(uint8_t* rdram, recomp_context* ctx) {
    driver("free", rdram, {low(ctx->r4), low(ctx->r5)});
    word(rdram, low(ctx->r5), reply(124) * 256);
    ctx->r2 = 0;
}
void func_8007B490(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t index = low(ctx->r5);
    driver("note", rdram, {low(ctx->r4), index, low(ctx->r6)});
    ctx->r2 = 5;
    if (!(guest_word(rdram, kNotes) >> index & 1)) return;
    const uint32_t failures = guest_word(rdram, kFailures);
    if (failures != 0 && reply(2)) {
        word(rdram, kFailures, failures - 1);
        ctx->r2 = 4;
        return;
    }
    for (uint32_t i = 0; i < 32; ++i)
        byte(rdram, low(ctx->r6) + i, static_cast<int>((guest_word(rdram, kSeed) >> (i & 7)) * (i + 1) + index * 7));
    ctx->r2 = 0;
}
void func_8007B780(uint8_t* rdram, recomp_context* ctx) {
    driver("repair", rdram, {low(ctx->r4)});
    answer(ctx, 12);
}
void func_8007B9E0(uint8_t* rdram, recomp_context* ctx) {
    driver("format", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    answer(ctx, 12);
}
void func_8007BDE0(uint8_t* rdram, recomp_context* ctx) {
    std::vector<uint32_t> arguments{low(ctx->r4), low(ctx->r5), low(ctx->r6)};
    const uint32_t file = extra_text(rdram, ctx, arguments);
    driver("find", rdram, arguments);
    word(rdram, file, reply(16));
    answer(ctx, 8);
}
void func_8007BFA0(uint8_t* rdram, recomp_context* ctx) {
    std::vector<uint32_t> arguments{low(ctx->r4), low(ctx->r5), low(ctx->r6)};
    arguments.push_back(extra_text(rdram, ctx, arguments));
    driver("allocate", rdram, arguments);
    word(rdram, stacked(rdram, ctx, 0x18), reply(16));
    answer(ctx, 12);
}
void func_8007C84C(uint8_t* rdram, recomp_context* ctx) {
    driver("transfer", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10),
                               stacked(rdram, ctx, 0x14)});
    answer(ctx, 8);
}
void func_8007CC50(uint8_t* rdram, recomp_context* ctx) {
    std::vector<uint32_t> arguments{low(ctx->r4), low(ctx->r5), low(ctx->r6)};
    extra_text(rdram, ctx, arguments);
    driver("delete", rdram, arguments);
    answer(ctx, 6);
}
}

static std::vector<uint32_t> scan(uint8_t* rdram, Random& random, unsigned) {
    word(rdram, kSeed, random.next());
    word(rdram, 0x8008c1d0u, random.chance(80));
    word(rdram, 0x80112670u, random.next());
    word(rdram, 0x80110d60u, 0x80112658u + random.below(2) * 0x20);
    for (uint32_t port = 0; port < 4; ++port) {
        word(rdram, kProbe + port * 4, static_cast<uint32_t>(random.chance(50) ? 10 : random.pick({0, 1, 2, 4, 11})));
        word(rdram, kOpen + port * 4, static_cast<uint32_t>(random.pick({0, 1, 2, 3, 4, 4, 5, 10, 10, 11, 12, -1})));
        word(rdram, kMotor + port * 4, static_cast<uint32_t>(random.pick({0, 0, 0, 1, 4, 11, 5})));
        for (uint32_t table = 0x80110f08u; table < 0x80110f48u; table += 0x10)
            word(rdram, table + port * 4, random.chance(50));
    }
    word(rdram, kMask, random.chance(20) ? 0 : random.below(256));
    const uint32_t allowed = random.chance(80) ? 16 : random.between(1, 16);
    const uint32_t present = random.chance(15) ? 0 : random.next() & ((1u << allowed) - 1);
    word(rdram, kNotes, present);
    word(rdram, kAllowed, allowed);
    word(rdram, kFailures, random.chance(30) ? random.below(5) : 0);
    for (uint32_t a = 0x80111020u; a < 0x80111bd0u; a += 4) word(rdram, a, random.next());
    half(rdram, 0x800985f8u, random.between(-1, 3));
    word(rdram, 0x80110f48u, static_cast<uint32_t>(random.chance(90) ? random.between(-1, 3) : random.pick({-2, 4, 100})));
    word(rdram, 0x80112650u, random.next());
    return {random.chance(90) ? random.below(3) : 3};
}

// Text with the letters a player's Pak can hold and some it cannot.
static void text(uint8_t* rdram, Random& random, uint32_t a, uint32_t longest) {
    const uint32_t length = random.below(longest + 1);
    for (uint32_t i = 0; i < length; ++i) {
        const int letter = random.chance(20) ? random.between(1, 255)
            : random.chance(30) ? random.pick({' ', '/', '0', '9', '@', 'A', 'Z', '[', '`', 'a', 'z', '{', '?', '"'})
            : random.between('0', 'z');
        byte(rdram, a + i, letter);
    }
    byte(rdram, a + length, 0);
}
static std::vector<uint32_t> convert(uint8_t* rdram, Random& random, unsigned) {
    text(rdram, random, kText, 40);
    for (uint32_t i = 0; i < 48; i += 4) word(rdram, kOut + i, random.next());
    return {kOut, kText};
}

// A file of the game or a listed note, and a call that names it.
static std::vector<uint32_t> file(uint8_t* rdram, Random& random, bool plain_flag) {
    scan(rdram, random, 0);
    // The scan at the end of a call is compared on its own; keep this one short.
    if (random.chance(80)) word(rdram, 0x80110f48u, 0xffffffffu);
    text(rdram, random, kText, 16);
    text(rdram, random, kExtension, 4);
    if (random.chance(20)) byte(rdram, kExtension, 0);
    const uint32_t company = random.chance(50) ? 0x3630 : random.next(), game = random.next();
    if (plain_flag) return {kText, kExtension, company, game, random.chance(30) ? random.next() << 8 : random.next()};
    const uint32_t size = random.chance(30) ? random.below(64) * 32 : random.chance(90) ? random.below(4000) : random.next();
    return {kText, kExtension, company, game, kData + random.below(64) * 8, size};
}
static std::vector<uint32_t> named(uint8_t* rdram, Random& random, unsigned) { return file(rdram, random, true); }
static std::vector<uint32_t> stored(uint8_t* rdram, Random& random, unsigned) { return file(rdram, random, false); }

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    int failed = 0;
    // A Pak that counts notes but allows none would never end the scan.
    failed |= COMPARE_BODY(func_80069710, base, 6000, scan, {0x80068ee1u}, 1, kInteger);
    failed |= COMPARE_BODY(func_80069E7C, base, 1500, scan, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80069ED8, base, 1500, scan, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80069F44, base, 4000, convert, {});
    failed |= COMPARE_BODY(func_8006A05C, base, 2000, convert, {});
    failed |= COMPARE_BODY(func_8006A0D4, base, 4000, named, {}, 1, kInteger);
    // func_8006A0D4 returns -4 to 1 only.
    failed |= COMPARE_BODY(func_8006A22C, base, 6000, stored, {0x80069701u}, 1, kInteger);
    failed |= COMPARE_BODY(func_8006A4BC, base, 4000, stored, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_8006A684, base, 4000, named, {}, 1, kInteger);
    return failed;
}
