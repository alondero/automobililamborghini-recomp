// USA Controller Pak block transfer parity against its generated ROM oracle.
// The transfer stand-in answers the staged block with good and bad checksums.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_80084D60);
PARITY_BODY(func_80084E10);
PARITY_BODY(func_8008418C);
PARITY_BODY(func_800850E4);
PARITY_BODY(func_8007ADE4);
PARITY_BODY(func_80083F70);
PARITY_BODY(func_80084EE0);
PARITY_BODY(func_80083EFC);
PARITY_BODY(func_8007AF60);

namespace {
constexpr uint32_t kBuffer = 0x8011c6d0u, kPak = 0x80110d68u, kData = 0x80300000u, kQueue = 0x80112658u;
uint32_t answer_seed;   // set by each case
int bad_checksum, silent, status_reply, rumble, serial_port;

uint32_t portable(uint32_t a) { return a >= 0x807fe000u && a < 0x807ff000u ? 0x57ac0000u : a; }
void log(const char* name, uint8_t* rdram, std::vector<uint32_t> arguments) {
    for (uint32_t& a : arguments) a = portable(a);
    uint64_t hash = 0;
    const auto add = [&](uint32_t start, uint32_t size) {
        for (uint32_t a = start; a < start + size; a += 4) hash = (hash ^ static_cast<uint32_t>(get_word(rdram, a))) * 0x100000001b3ull;
    };
    add(0x8011c680u, 4);
    add(kBuffer, 64);
    add(kPak, 0x68);
    add(kData, 0x40);
    add(0x8011c710u, 0x240);
    calls.push_back({name, hash, std::move(arguments)});
}
// The original never sets the last byte of a request on its stack; the source
// sends 0xff there, so the stack starts with that.
void fill_stack(uint8_t* rdram) { std::memset(rdram + 0x7fe000, 0xff, 0x1000); }

int checksum(uint8_t* rdram, uint32_t data) {
    int c = 0;
    for (uint32_t i = 0; i < 33 * 8; ++i) {
        const int in = i < 256 ? MEM_BU(0, address(data + i / 8)) >> (7 - i % 8) & 1 : 0;
        c = c << 1 | in;
        if (c & 0x100) c ^= 0x185;
    }
    return c;
}
}  // namespace

extern "C" {
void func_8007F710(uint8_t* rdram, recomp_context*) { log("lock", rdram, {}); }
void func_8007F754(uint8_t* rdram, recomp_context*) { log("unlock", rdram, {}); }
void func_80083100(uint8_t* rdram, recomp_context* ctx) {
    log("status", rdram, {low(ctx->r4), low(ctx->r5)});
    ctx->r2 = address(reply(100) < static_cast<uint32_t>(status_reply) ? reply(3) ? reply(3) + 1 : 4 : 0);
}
void func_8007F780(uint8_t* rdram, recomp_context* ctx) {
    log("transfer", rdram, {low(ctx->r4), low(ctx->r5)});
    if (low(ctx->r4) == 0) {
        Random random{answer_seed ^ static_cast<uint32_t>(calls.size()) * 40503u};
        const uint32_t at = kBuffer + static_cast<uint32_t>(serial_port > 0 ? serial_port : 0);
        const bool read = MEM_BU(3, address(at)) == 2;
        if (read) {
            const bool echo = random.chance(static_cast<unsigned>(rumble));
            for (uint32_t i = 0; i < 32; ++i) byte(rdram, at + 6 + i, echo ? 0x80 : static_cast<int>(random.below(256)));
        }
        int c = checksum(rdram, at + 6);
        if (random.chance(static_cast<unsigned>(bad_checksum))) c ^= random.pick({0xff, 1, 0x80});
        byte(rdram, at + 0x26, c);
        const int size = MEM_BU(2, address(at)) & 0x3f;
        byte(rdram, at + 2, random.chance(static_cast<unsigned>(silent)) ? size | random.pick({0x40, 0x80, 0xc0}) : size);
    }
    ctx->r2 = address(reply(7));
}
void osRecvMesg_recomp(uint8_t* rdram, recomp_context* ctx) {
    log("receive", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    ctx->r2 = 0;
}
void osRecvMesg(uint8_t* rdram, recomp_context* ctx) { osRecvMesg_recomp(rdram, ctx); }
}

static void state(uint8_t* rdram, Random& random) {
    for (uint32_t a = kData; a < kData + 0x100; a += 4) word(rdram, a, random.next());
    for (uint32_t a = 0x8011c680u; a < 0x8011c950u; a += 4) word(rdram, a, random.next());
    for (uint32_t a = kPak; a < kPak + 0x1a0; a += 4) word(rdram, a, random.next());
    fill_stack(rdram);
    answer_seed = random.next();
    bad_checksum = random.pick({0, 0, 30, 100});
    silent = random.pick({0, 0, 0, 25});
    status_reply = random.pick({0, 0, 30, 100});
    rumble = random.pick({0, 60, 100});
}
static uint32_t block_number(Random& random) {
    if (random.chance(30)) return random.below(9);
    if (random.chance(20)) return random.pick({0x400, 0x600, 0x3ff, 0x7ff});
    if (random.chance(30)) return random.next();        // the halfword counts
    return random.below(0x800);
}
static int port_number(Random& random) {
    serial_port = random.chance(10) ? -static_cast<int>(random.below(4)) - 1 : static_cast<int>(random.below(4));
    return serial_port;
}

static std::vector<uint32_t> address_checksum(uint8_t*, Random& random, unsigned index) {
    return {index < 0x800 ? index : random.next()};
}
static std::vector<uint32_t> data_checksum(uint8_t* rdram, Random& random, unsigned index) {
    state(rdram, random);
    if (index < 256) for (uint32_t i = 0; i < 32; ++i) byte(rdram, kData + i, i == index / 8 ? 1 << index % 8 : 0);
    return {kData + random.below(4) * (index >= 256)};
}
static std::vector<uint32_t> read_request(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    return {static_cast<uint32_t>(port_number(random)), block_number(random)};
}
static std::vector<uint32_t> write_request(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    return {static_cast<uint32_t>(port_number(random)), block_number(random), kData + random.below(8)};
}
static std::vector<uint32_t> motor_request(uint8_t* rdram, Random& random, unsigned) {
    auto arguments = write_request(rdram, random, 0);
    arguments.push_back(random.pick({0, 1}) ? 0x8011c710u + random.below(8) * 64 : 0x80300080u);
    return arguments;
}
static std::vector<uint32_t> read_block(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    return {kQueue, static_cast<uint32_t>(port_number(random)), block_number(random), kData + random.below(8)};
}
static std::vector<uint32_t> write_block(uint8_t* rdram, Random& random, unsigned) {
    auto arguments = read_block(rdram, random, 0);
    arguments.push_back(static_cast<uint32_t>(random.pick({0, 0, 1, 1, 2, 257})));
    return arguments;
}
static std::vector<uint32_t> bank_switch(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    word(rdram, kPak + 8, static_cast<uint32_t>(port_number(random)));
    return {kPak};
}
static std::vector<uint32_t> open_rumble(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    if (random.chance(40)) bad_checksum = silent = 0;
    serial_port = static_cast<int>(random.below(4));
    return {kQueue, kPak + static_cast<uint32_t>(serial_port) * 0x68, static_cast<uint32_t>(serial_port)};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80084D60, base, 4000, address_checksum, {}, 1, kInteger) ||
        COMPARE_BODY(func_80084E10, base, 2000, data_checksum, {}, 1, kInteger) ||
        COMPARE_BODY(func_8008418C, base, 2000, read_request, {}) ||
        COMPARE_BODY(func_800850E4, base, 2000, write_request, {}) ||
        COMPARE_BODY(func_8007ADE4, base, 2000, motor_request, {}) ||
        COMPARE_BODY(func_80083F70, base, 4000, read_block, {}, 1, kInteger) ||
        COMPARE_BODY(func_80084EE0, base, 4000, write_block, {}, 1, kInteger) ||
        COMPARE_BODY(func_80083EFC, base, 2000, bank_switch, {}, 1, kInteger) ||
        COMPARE_BODY(func_8007AF60, base, 4000, open_rumble, {}, 1, kInteger);
}
