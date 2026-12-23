// USA serial port driver parity against its generated ROM oracle. The transfer
// stand-in answers the staged requests like the serial interface.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_8007A170);
PARITY_BODY(func_8007A368);
PARITY_BODY(func_8007A438);
PARITY_BODY(func_8007A530);
PARITY_BODY(func_8007A6D0);
PARITY_BODY(func_8007A7CC);
PARITY_BODY(func_8007F6C0);
PARITY_BODY(func_8007F710);
PARITY_BODY(func_8007F754);
PARITY_BODY(func_80083100);

namespace {
constexpr uint32_t kPadBuffer = 0x8011c640u, kAccessoryBuffer = 0x8011c6d0u;
constexpr uint32_t kQueue = 0x80112658u, kOut = 0x80300000u;
uint32_t answer_seed;   // set by each case
int answer_kind;

uint32_t portable(uint32_t a) { return a >= 0x807fe000u && a < 0x807ff000u ? 0x57ac0000u : a; }

// Every state the driver owns is part of each logged call.
void log(const char* name, uint8_t* rdram, std::vector<uint32_t> arguments) {
    for (uint32_t& a : arguments) a = portable(a);
    uint64_t hash = 0;
    for (uint32_t a = 0x8011c640u; a < 0x8011c710u; a += 4) hash = (hash ^ static_cast<uint32_t>(get_word(rdram, a))) * 0x100000001b3ull;
    for (uint32_t a : {0x8008d110u, 0x8008d200u, 0x8011dcd0u, 0x8011dcd8u, kOut, kOut + 4})
        hash = (hash ^ static_cast<uint32_t>(get_word(rdram, a))) * 0x100000001b3ull;
    calls.push_back({name, hash, std::move(arguments)});
}
uint64_t pair(gpr high, gpr low_half) { return static_cast<uint64_t>(low(high)) << 32 | low(low_half); }
void set_pair(recomp_context* ctx, uint64_t v) {
    ctx->r2 = address(static_cast<uint32_t>(v >> 32));
    ctx->r3 = address(static_cast<uint32_t>(v));
}
// Locals that the original never sets hold the same bytes for both versions.
void fill_stack(uint8_t* rdram, int value) { std::memset(rdram + 0x7fe000, value, 0x1000); }

void answer(uint8_t* rdram, uint32_t buffer, Random& random, int kind) {
    for (uint32_t port = 0; port < 4; ++port) {
        const uint32_t a = buffer + port * 8;
        int error = 0, status = 1;
        switch (kind) {
        case 0: error = random.chance(40) ? random.pick({0x40, 0x80, 0xc0}) : 0; status = static_cast<int>(random.below(8)); break;
        case 1: status = random.chance(85) ? 4 | static_cast<int>(random.below(256)) : static_cast<int>(random.below(256)); break;
        case 2: status = 4 | static_cast<int>(random.below(256)); break;
        case 3: status = random.pick({0, 1, 2, 3, 5}); break;
        }
        byte(rdram, a + 2, 3 | error);
        byte(rdram, a + 4, static_cast<int>(random.below(256)));
        byte(rdram, a + 5, static_cast<int>(random.below(256)));
        byte(rdram, a + 6, status);
    }
}
}  // namespace

extern "C" {
void func_80082F90(uint8_t* rdram, recomp_context* ctx) {
    log("time", rdram, {});
    set_pair(ctx, pair(static_cast<gpr>(get_word(rdram, 0x80300100u)), static_cast<gpr>(get_word(rdram, 0x80300104u))));
}
void func_8007DEE8(uint8_t* rdram, recomp_context* ctx) {
    log("multiply", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)});
    set_pair(ctx, pair(ctx->r4, ctx->r5) * pair(ctx->r6, ctx->r7));
}
void func_8007DDE8(uint8_t* rdram, recomp_context* ctx) {
    log("divide", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)});
    // The second quotient differs from the first, so using the wrong one shows.
    set_pair(ctx, pair(ctx->r4, ctx->r5) / pair(ctx->r6, ctx->r7) + (calls.size() > 5 ? 12345 : 0));
}
void func_8007F780(uint8_t* rdram, recomp_context* ctx) {
    log("transfer", rdram, {low(ctx->r4), low(ctx->r5)});
    if (low(ctx->r4) == 0) {
        Random random{answer_seed ^ static_cast<uint32_t>(calls.size()) * 40503u};
        answer(rdram, low(ctx->r5), random, answer_kind);
    }
    ctx->r2 = address(reply(3) == 0 ? 0xffffffffu : reply(9));
}
void osSetTimer_recomp(uint8_t* rdram, recomp_context* ctx) {
    log("timer", rdram, {low(ctx->r4), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10), stacked(rdram, ctx, 0x14),
                         stacked(rdram, ctx, 0x18), stacked(rdram, ctx, 0x1c)});
}
void osCreateMesgQueue_recomp(uint8_t* rdram, recomp_context* ctx) {
    log("create queue", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    word(rdram, low(ctx->r4), low(ctx->r6));
}
void osSendMesg_recomp(uint8_t* rdram, recomp_context* ctx) {
    log("send", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    ctx->r2 = 0;
}
void osRecvMesg_recomp(uint8_t* rdram, recomp_context* ctx) {
    log("receive", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    if (low(ctx->r5) != 0) word(rdram, low(ctx->r5), reply(0xffffffffu));
    ctx->r2 = 0;
}
// The oracle keeps the plain names.
void osSetTimer(uint8_t* rdram, recomp_context* ctx) { osSetTimer_recomp(rdram, ctx); }
void osCreateMesgQueue(uint8_t* rdram, recomp_context* ctx) { osCreateMesgQueue_recomp(rdram, ctx); }
void osSendMesg(uint8_t* rdram, recomp_context* ctx) { osSendMesg_recomp(rdram, ctx); }
void osRecvMesg(uint8_t* rdram, recomp_context* ctx) { osRecvMesg_recomp(rdram, ctx); }
}

static void state(uint8_t* rdram, Random& random) {
    for (uint32_t a = 0x8011c640u; a < 0x8011c710u; a += 4) word(rdram, a, random.next());
    for (uint32_t a = kOut; a < kOut + 0x40; a += 4) word(rdram, a, random.next());
    byte(rdram, 0x8011c681, random.pick({0, 1, 2, 3, 4, 4, 4}));
    word(rdram, 0x8008d110, 0);
    word(rdram, 0x8008d200, random.chance(50) ? 1 : 0);
    fill_stack(rdram, random.pick({0, 0, 0xff, 0x04, 0x03, 0x01, 0x5a}));
    answer_seed = random.next();
    answer_kind = random.between(0, 3);
}

static std::vector<uint32_t> start(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    if (random.chance(10)) word(rdram, 0x8008d110, random.pick({1, -1, 256}));
    const uint64_t rate = random.chance(70) ? 46875000 : random.pick({1000000, 62500000, 3});
    word(rdram, 0x8008d080, 0);
    word(rdram, 0x8008d084, static_cast<uint32_t>(rate));
    const uint64_t limit = rate / 2;
    uint64_t now = 0;
    switch (random.below(6)) {
    case 0: now = limit; break;
    case 1: now = limit ? limit - 1 : 0; break;
    case 2: now = limit + 1; break;
    case 3: now = random.next() % (limit + 1); break;
    case 4: now = static_cast<uint64_t>(random.below(5)) << 32 | random.next(); break;
    case 5: now = ~0ull; break;
    }
    if (random.chance(15)) {     // a limit past 32 bits
        word(rdram, 0x8008d080, 2 + random.below(4));
        now = (static_cast<uint64_t>(random.below(4)) << 32) + (random.chance(50) ? limit : random.next());
    }
    word(rdram, 0x80300100, static_cast<uint32_t>(now >> 32));
    word(rdram, 0x80300104, static_cast<uint32_t>(now));
    return {kQueue + random.below(4) * 4, kOut + random.below(3), kOut + 4 + random.below(4) * 2};
}
static std::vector<uint32_t> stage(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    if (random.chance(15)) byte(rdram, 0x8011c681, random.pick({5, 6, 7}));
    return {random.chance(50) ? random.below(256) : random.next()};
}
static std::vector<uint32_t> decode(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    if (random.chance(60)) {
        answer(rdram, kPadBuffer, random, answer_kind);
        answer(rdram, kAccessoryBuffer, random, answer_kind);
    }
    if (random.chance(15)) byte(rdram, 0x8011c681, random.pick({5, 6, 7, 8}));
    return {kOut + random.below(4), kOut + 4 + random.below(4) * 2};
}
static std::vector<uint32_t> query(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    return {kQueue, kOut + random.below(4)};
}
static std::vector<uint32_t> query_port(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    byte(rdram, 0x8011c681, 4);
    return {kQueue, random.below(4)};
}
static std::vector<uint32_t> lock(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    if (random.chance(30)) word(rdram, 0x8008d200, random.next());
    return {};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_8007A170, base, 3000, start, {}, 1, kInteger) ||
        COMPARE_BODY(func_8007A368, base, 2000, decode, {}) ||
        COMPARE_BODY(func_8007A438, base, 1000, stage, {}) ||
        COMPARE_BODY(func_8007A530, base, 3000, query, {}, 1, kInteger) ||
        COMPARE_BODY(func_8007A6D0, base, 1000, stage, {}) ||
        COMPARE_BODY(func_8007A7CC, base, 2000, decode, {}) ||
        COMPARE_BODY(func_8007F6C0, base, 200, lock, {}) ||
        COMPARE_BODY(func_8007F710, base, 500, lock, {}) ||
        COMPARE_BODY(func_8007F754, base, 200, lock, {}) ||
        COMPARE_BODY(func_80083100, base, 3000, query_port, {}, 1, kInteger);
}
