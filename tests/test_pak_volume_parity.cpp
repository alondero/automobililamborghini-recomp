// USA Controller Pak volume parity against its generated ROM oracle. The block
// transfers work on a Pak of one to 62 banks kept in guest RAM, so the final
// contents of the Pak are compared too.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_8007A8A0);
PARITY_BODY(func_80083210);
PARITY_BODY(func_8008326C);
PARITY_BODY(func_800832D4);
PARITY_BODY(func_800836EC);
PARITY_BODY(func_80083884);
PARITY_BODY(func_80083AE0);
PARITY_BODY(func_80083BDC);
PARITY_BODY(func_80084300);
PARITY_BODY(func_800849C4);
PARITY_BODY(func_80084B78);
PARITY_BODY(func_8007B780);
PARITY_BODY(func_8007B9E0);

namespace {
constexpr uint32_t kImage = 0x80500000u, kBankSize = 0x8000u, kSelected = 0x804ffff0u;
constexpr uint32_t kPak = 0x80110f50u, kQueue = 0x80112658u, kWork = 0x80300000u, kPort = 2;
constexpr uint32_t kCopies[] = {1, 3, 4, 6};
int banks_present;              // set by each case; an absent bank repeats the present ones
unsigned fault_at, fault_end, stuck_block;
uint32_t fault_code, port_status;

int get_byte(uint8_t* rdram, uint32_t a) { return MEM_BU(0, address(a)); }
uint32_t portable(uint32_t a) { return a >= 0x807fe000u && a < 0x807ff000u ? 0x57ac0000u : a; }
void log(const char* name, uint8_t* rdram, std::vector<uint32_t> arguments) {
    for (uint32_t& a : arguments) a = portable(a);
    uint64_t hash = 0;
    for (uint32_t a = kPak; a < kPak + 0x68; a += 4) hash = (hash ^ static_cast<uint32_t>(get_word(rdram, a))) * 0x100000001b3ull;
    calls.push_back({name, hash, std::move(arguments)});
}
void fill_stack(uint8_t* rdram, uint32_t value) {
    for (uint32_t a = 0x807fe000u; a < 0x807ff000u; a += 4) word(rdram, a, value);
}
bool failed(recomp_context* ctx) {
    ctx->r2 = 0;
    if (calls.size() < fault_at || calls.size() >= fault_end) return false;
    ctx->r2 = address(fault_code);
    return true;
}
uint32_t block_address(uint8_t* rdram, uint32_t block) {
    const uint32_t bank = static_cast<uint32_t>(get_word(rdram, kSelected)) % static_cast<uint32_t>(banks_present);
    return kImage + bank * kBankSize + (block & 0x3ff) * 32;
}
}  // namespace

extern "C" {
void func_80086520(uint8_t* rdram, recomp_context* ctx) {
    log("clock", rdram, {});
    ctx->r2 = address(reply(0xffffffffu));
}
void func_8007F710(uint8_t* rdram, recomp_context*) { log("lock", rdram, {}); }
void func_8007F754(uint8_t* rdram, recomp_context*) { log("unlock", rdram, {}); }
void func_80083100(uint8_t* rdram, recomp_context* ctx) {
    log("status", rdram, {low(ctx->r4), low(ctx->r5)});
    ctx->r2 = address(port_status);
}
void func_80083EFC(uint8_t* rdram, recomp_context* ctx) {
    log("bank", rdram, {low(ctx->r4)});
    if (!failed(ctx)) word(rdram, kSelected, MEM_BU(0x65, ctx->r4));
}
void func_80083F70(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t block = low(ctx->r6) & 0xffff;
    log("read", rdram, {low(ctx->r4), low(ctx->r5), block, low(ctx->r7)});
    if (failed(ctx)) return;
    for (uint32_t i = 0; i < 32; ++i) byte(rdram, low(ctx->r7) + i, MEM_B(0, address(block_address(rdram, block) + i)));
}
void func_80084EE0(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t block = low(ctx->r6) & 0xffff, force = stacked(rdram, ctx, 0x10);
    std::vector<uint32_t> arguments{low(ctx->r4), low(ctx->r5), block, low(ctx->r7), force};
    uint32_t data[8];
    for (uint32_t i = 0; i < 32; ++i) data[i / 4] = data[i / 4] << 8 | MEM_BU(0, address(low(ctx->r7) + i));
    log("write", rdram, arguments);
    calls.back().arguments.insert(calls.back().arguments.end(), data, data + 8);
    if (failed(ctx) || block == stuck_block || (force != 1 && block > 0 && block < 7)) return;
    for (uint32_t i = 0; i < 8; ++i) word(rdram, block_address(rdram, block) + i * 4, data[i]);
}
}

namespace {
// The Pak under construction.
struct Image {
    uint8_t* rdram;
    int banks;
    uint32_t block(int bank, uint32_t number) const { return kImage + static_cast<uint32_t>(bank) * kBankSize + number * 32; }
    int first_page() const { return banks * 2 + 3; }
    uint32_t table(int bank, bool mirror) const { return block(0, 8 + static_cast<uint32_t>((mirror ? banks : 0) + bank) * 8); }
    uint32_t note(int index) const { return block(0, 8 + static_cast<uint32_t>(banks) * 16 + static_cast<uint32_t>(index)); }
};

void sign_identity(uint8_t* rdram, uint32_t at) {
    int sum = 0, inverted = 0;
    for (uint32_t i = 0; i < 28; i += 2) {
        sum += get_half(rdram, at + i);
        inverted += ~get_half(rdram, at + i);
    }
    half(rdram, at + 28, sum);
    half(rdram, at + 30, inverted);
}
void build_identity(uint8_t* rdram, Random& random, uint32_t at, int banks, int device) {
    for (uint32_t i = 0; i < 24; i += 4) word(rdram, at + i, random.next());
    half(rdram, at + 24, device);
    byte(rdram, at + 26, banks);
    byte(rdram, at + 27, static_cast<int>(random.below(4)));
    sign_identity(rdram, at);
}
void sign_table(const Image& p, int bank, bool mirror) {
    const uint32_t at = p.table(bank, mirror);
    int sum = 0;
    for (int i = bank ? 2 : p.first_page() * 2; i < 256; ++i) sum += get_byte(p.rdram, at + static_cast<uint32_t>(i));
    byte(p.rdram, at + 1, sum);
}

int random_link(const Image& p, Random& random) {
    if (random.chance(30)) return random.pick({0, 1, 2, 3, 4, 0x80, 0xff, 0x100, 0x200, 0xffff});
    return static_cast<int>(random.below(static_cast<unsigned>(p.banks + 1))) << 8 | random.between(1, 160);
}

// A formatted Pak with up to six notes and, as asked, damage of every kind.
void build(const Image& p, Random& random, int damage) {
    uint8_t* const rdram = p.rdram;
    build_identity(rdram, random, p.block(0, 1), p.banks, random.chance(static_cast<unsigned>(damage / 3)) ? 0x10 : 1 | static_cast<int>(random.below(8)) << 4);
    for (uint32_t copy : {3u, 4u, 6u})
        for (uint32_t i = 0; i < 32; i += 4) word(rdram, p.block(0, copy) + i, static_cast<uint32_t>(get_word(rdram, p.block(0, 1) + i)));
    for (uint32_t copy : kCopies)
        if (random.chance(static_cast<unsigned>(damage))) half(rdram, p.block(0, copy) + random.below(16) * 2, static_cast<int>(random.next()));
    if (random.chance(static_cast<unsigned>(damage / 4)))
        for (uint32_t copy : kCopies) byte(rdram, p.block(0, copy) + 5, static_cast<int>(random.below(256)));
    for (uint32_t i = 0; i < 32; i += 4) {
        word(rdram, p.block(0, 0) + i, random.next());
        word(rdram, p.block(0, 7) + i, random.next());
    }
    for (int bank = 0; bank < p.banks; ++bank)
        for (int page = 0; page < 128; ++page)
            half(rdram, p.table(bank, false) + static_cast<uint32_t>(page) * 2, page < (bank ? 1 : p.first_page()) ? 0 : 3);
    const auto free_page = [&](int near) {
        for (;;) {
            const int bank = near >= 0 && random.chance(70) ? near : static_cast<int>(random.below(static_cast<unsigned>(p.banks)));
            const int page = random.between(bank ? 1 : p.first_page(), 127);
            if (get_half(rdram, p.table(bank, false) + static_cast<uint32_t>(page) * 2) == 3) return bank << 8 | page;
        }
    };
    const auto link = [&](int page) { return p.table(page >> 8, false) + static_cast<uint32_t>(page & 255) * 2; };
    for (int i = 0; i < 16; ++i) {
        const uint32_t at = p.note(i);
        for (uint32_t k = 0; k < 32; k += 4) word(rdram, at + k, 0);
        if (!random.chance(35) || p.first_page() > 100) continue;
        for (uint32_t k = 8; k < 32; k += 4) word(rdram, at + k, random.next());
        word(rdram, at, random.next() | 1);
        half(rdram, at + 4, static_cast<int>(random.next() | 1));
        int page = free_page(-1);
        half(rdram, at + 6, page);
        half(rdram, link(page), 1);
        for (int more = random.between(0, 4); more > 0; --more) {
            const int next = free_page(page >> 8);
            half(rdram, link(page), next);
            half(rdram, link(next), 1);
            page = next;
        }
        if (random.chance(static_cast<unsigned>(damage / 3))) half(rdram, link(page), random_link(p, random));
        if (random.chance(static_cast<unsigned>(damage / 4))) half(rdram, at + 6, random_link(p, random));
        if (random.chance(static_cast<unsigned>(damage / 4))) word(rdram, at, 0);
        if (random.chance(static_cast<unsigned>(damage / 4))) half(rdram, at + 4, 0);
    }
    for (int bank = 0; bank < p.banks; ++bank) {
        if (random.chance(static_cast<unsigned>(damage / 4)))
            half(rdram, p.table(bank, false) + static_cast<uint32_t>(random.between(bank ? 1 : p.first_page(), 127)) * 2, random_link(p, random));
        sign_table(p, bank, false);
        for (uint32_t i = 0; i < 256; i += 4) word(rdram, p.table(bank, true) + i, static_cast<uint32_t>(get_word(rdram, p.table(bank, false) + i)));
        if (random.chance(static_cast<unsigned>(damage / 3))) byte(rdram, p.table(bank, false) + 1, static_cast<int>(random.below(256)));
        if (random.chance(static_cast<unsigned>(damage / 5))) half(rdram, p.table(bank, false) + static_cast<uint32_t>(random.between(p.first_page(), 127)) * 2, random_link(p, random));
        if (random.chance(static_cast<unsigned>(damage / 5))) half(rdram, p.table(bank, true) + static_cast<uint32_t>(random.below(128)) * 2, random_link(p, random));
    }
}

void describe(const Image& p, Random& random) {
    uint8_t* const rdram = p.rdram;
    for (uint32_t a = kPak; a < kPak + 0x68; a += 4) word(rdram, a, random.next());
    word(rdram, kPak, random.below(4));
    word(rdram, kPak + 4, kQueue);
    word(rdram, kPak + 8, kPort);
    for (uint32_t i = 0; i < 32; i += 4) word(rdram, kPak + 12 + i, static_cast<uint32_t>(get_word(rdram, p.block(0, 1) + i)));
    word(rdram, kPak + 0x50, 16);
    word(rdram, kPak + 0x54, 8);
    word(rdram, kPak + 0x58, static_cast<uint32_t>(8 + p.banks * 8));
    word(rdram, kPak + 0x5c, static_cast<uint32_t>(8 + p.banks * 16));
    word(rdram, kPak + 0x60, static_cast<uint32_t>(p.first_page()));
    byte(rdram, kPak + 0x64, p.banks);
    byte(rdram, kPak + 0x65, random.chance(60) ? 0 : static_cast<int>(random.below(static_cast<unsigned>(p.banks))));
}

void faults(Random& random, int percent, unsigned longest) {
    stuck_block = ~0u;
    port_status = 0;
    fault_at = fault_end = 0;
    if (!random.chance(static_cast<unsigned>(percent))) return;
    fault_at = 1 + random.below(random.chance(40) ? 12 : longest);
    fault_end = fault_at + static_cast<unsigned>(random.pick({1, 1, 2, 9}));
    fault_code = static_cast<uint32_t>(random.pick({1, 2, 2, 4}));
}

Image pak(uint8_t* rdram, Random& random, int damage, bool rare_sizes = false) {
    Image p{rdram, random.pick({1, 1, 2, 3, 9})};
    if (rare_sizes) p.banks = random.pick({1, 1, 2, 3});
    banks_present = p.banks;
    word(rdram, kSelected, 0);
    build(p, random, damage);
    describe(p, random);
    word(rdram, kSelected, static_cast<uint32_t>(MEM_BU(0x65, address(kPak))));
    fill_stack(rdram, 0);
    return p;
}
}  // namespace

static std::vector<uint32_t> sum(uint8_t* rdram, Random& random, unsigned) {
    for (uint32_t i = 0; i < 0x400; i += 4) word(rdram, kWork + i, random.chance(20) ? 0xffffffffu : random.next());
    return {kWork + random.below(8), random.chance(20) ? static_cast<uint32_t>(random.pick({0, -1, 1})) : random.below(0x3f0)};
}
static std::vector<uint32_t> identity_sum(uint8_t* rdram, Random& random, unsigned) {
    for (uint32_t i = 0; i < 0x60; i += 4) word(rdram, kWork + i, random.next());
    return {kWork, kWork + 28 + random.below(2) * 8, kWork + 30 + random.below(2) * 8};
}
static std::vector<uint32_t> rebuild(uint8_t* rdram, Random& random, unsigned index) {
    pak(rdram, random, 40, true);
    faults(random, 45, 40);
    if (random.chance(10)) stuck_block = static_cast<unsigned>(random.pick({0, 1, 3}));
    if (index % 500 == 0) {     // as many banks as can be counted, and more
        banks_present = random.pick({61, 62, 64});
        stuck_block = ~0u;
        fault_at = fault_end = 0;
    }
    for (uint32_t i = 0; i < 64; i += 4) word(rdram, kWork + i, random.next());
    return {kPak, kWork, random.chance(30) ? kWork : kWork + 32};
}
static std::vector<uint32_t> restore(uint8_t* rdram, Random& random, unsigned) {
    pak(rdram, random, random.pick({0, 40, 80}), true);
    faults(random, 40, 14);
    return {kPak, kWork};
}
static std::vector<uint32_t> load_pak(uint8_t* rdram, Random& random, unsigned) {
    pak(rdram, random, random.pick({0, 40, 80, 100}), true);
    faults(random, 30, 50);
    if (random.chance(20)) stuck_block = 0;
    return {kPak};
}
static std::vector<uint32_t> check(uint8_t* rdram, Random& random, unsigned) {
    pak(rdram, random, random.pick({0, 40}), true);
    if (random.chance(30)) byte(rdram, kPak + 12 + random.below(32), static_cast<int>(random.below(256)));
    faults(random, 50, 4);
    return {kPak};
}
static std::vector<uint32_t> table(uint8_t* rdram, Random& random, unsigned) {
    const Image p = pak(rdram, random, random.pick({0, 60, 100}));
    faults(random, 30, 30);
    for (uint32_t i = 0; i < 256; i += 4) word(rdram, kWork + i, random.next());
    const int bank = static_cast<int>(random.below(static_cast<unsigned>(p.banks)));
    return {kPak, kWork, static_cast<uint32_t>(random.pick({0, 0, 0, 1, 1, 2, 0x100, 0x101})),
            static_cast<uint32_t>(bank | random.pick({0, 0x100}))};
}
static std::vector<uint32_t> links(uint8_t* rdram, Random& random, unsigned) {
    pak(rdram, random, random.pick({0, 60, 100}));
    faults(random, 20, 60);
    for (uint32_t i = 0; i < 0x208; i += 4) word(rdram, kWork + i, random.next());
    if (random.chance(5)) byte(rdram, kPak + 0x64, 0);
    if (random.chance(5)) word(rdram, kPak + 0x60, static_cast<uint32_t>(random.pick({127, 128, 131})));
    return {kPak, kWork};
}
static std::vector<uint32_t> count(uint8_t* rdram, Random& random, unsigned) {
    const Image p = pak(rdram, random, random.pick({0, 60, 100}));
    faults(random, 20, 40);
    for (uint32_t i = 0; i < 0x208; i += 4) word(rdram, kWork + i, random.next());
    const int held = static_cast<int>(random.below(static_cast<unsigned>(p.banks)));
    byte(rdram, kWork + 256, random.chance(50) ? 0xff : held);
    for (uint32_t i = 0; i < 256; i += 4) word(rdram, kWork + i, static_cast<uint32_t>(get_word(rdram, p.table(held, false) + i)));
    int wanted = random_link(p, random);
    const uint32_t entry = p.table(static_cast<int>(random.below(static_cast<unsigned>(p.banks))), false) + static_cast<uint32_t>(random.between(p.first_page(), 127)) * 2;
    if (random.chance(50)) wanted = get_half(rdram, entry);
    if (random.chance(20)) half(rdram, kWork + static_cast<uint32_t>(p.first_page()) * 2, wanted);
    if (random.chance(5)) byte(rdram, kPak + 0x64, 0);
    if (random.chance(5)) word(rdram, kPak + 0x60, static_cast<uint32_t>(random.pick({127, 128, 131})));
    return {kPak, static_cast<uint32_t>(wanted) << 16 | (random.next() & 0xffff), kWork};
}
static std::vector<uint32_t> file_system(uint8_t* rdram, Random& random, unsigned) {
    const Image p = pak(rdram, random, random.pick({0, 30, 60, 100}));
    if (random.chance(20)) byte(rdram, kPak + 20, static_cast<int>(random.below(256)));
    if (random.chance(3)) word(rdram, kPak + 0x50, 0);
    if (random.chance(3)) byte(rdram, kPak + 0x64, 0);
    if (random.chance(5)) word(rdram, kPak + 0x60, static_cast<uint32_t>(random.pick({127, 128})));
    if (random.chance(1)) {     // a record without system pages; the table's end is then a page too
        word(rdram, kPak + 0x50, 0);
        word(rdram, kPak + 0x60, 0);
    }
    faults(random, 50, random.pick({40, 120, 250}));
    // An entry that cannot be erased. One with an owner could then hold a chain
    // that never ends, which hangs the original.
    const int stuck = static_cast<int>(random.below(16));
    if (random.chance(30) && (get_word(rdram, p.note(stuck)) == 0 || get_half(rdram, p.note(stuck) + 4) == 0))
        stuck_block = static_cast<unsigned>(8 + p.banks * 16 + stuck);
    return {kPak};
}
static std::vector<uint32_t> open_pak(uint8_t* rdram, Random& random, unsigned) {
    pak(rdram, random, random.pick({0, 30, 60, 100}));
    faults(random, 30, random.chance(50) ? 40 : 250);
    if (random.chance(10)) port_status = static_cast<uint32_t>(random.pick({1, 2, 4, -1}));
    if (random.chance(20)) stuck_block = 0;
    // These halfwords, repeated, make an identity whose checksums fit.
    fill_stack(rdram, random.pick({0, -1, 0x01010101, static_cast<int>(0xff9e0054u)}));
    return {kQueue + 4, kPak, kPort + random.below(2)};
}
static std::vector<uint32_t> format(uint8_t* rdram, Random& random, unsigned) {
    const Image p = pak(rdram, random, random.pick({0, 30, 100}));
    faults(random, 40, random.chance(50) ? 60 : 300);
    if (random.chance(3)) {     // more banks than the first one's table has room for
        half(rdram, p.block(0, 1) + 24, 1);
        byte(rdram, p.block(0, 1) + 26, 63);
        sign_identity(rdram, p.block(0, 1));
    }
    if (random.chance(10)) port_status = static_cast<uint32_t>(random.pick({1, 2, 4, -1}));
    return {kPak, kQueue + 4, kPort + random.below(2)};
}

// Rounding of a negative bank or page, which a byte never is.
static const std::set<uint32_t> kPositiveLinks{
    0x80083ed0, 0x80083ee0, 0x80083ee8, 0x80083ee9, 0x80083f08, 0x80083f10, 0x80083f11};
// The same roundings, and a full count at the start of a bank, which has
// already ended the function.
static const std::set<uint32_t> kPositiveCount{
    0x80083fa0, 0x80083fb0, 0x80083fb8, 0x80083fb9, 0x80084028, 0x80084030, 0x80084031, 0x800840ad};
// Every step before a note is erased leaves bank 0 switched in.
static const std::set<uint32_t> kFirstBank{0x80083940, 0x8008395c, 0x8008395d, 0x800839ec, 0x80083a08, 0x80083a09};
// Loading the identity leaves bank 0 switched in, 16 notes and a first page of
// at least 3.
static const std::set<uint32_t> kLoaded{0x8007ae70, 0x8007ae8c, 0x8007ae8d, 0x8007aecd, 0x8007af3d};

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80083210, base, 1000, sum, {}, 1, kInteger) ||
        COMPARE_BODY(func_8008326C, base, 1000, identity_sum, {}, 1, kInteger) ||
        COMPARE_BODY(func_800832D4, base, 3000, rebuild, {}, 1, kInteger) ||
        COMPARE_BODY(func_800836EC, base, 2000, restore, {}, 1, kInteger) ||
        COMPARE_BODY(func_80083884, base, 3000, load_pak, {}, 1, kInteger) ||
        COMPARE_BODY(func_8007B780, base, 3000, load_pak, {}, 1, kInteger) ||
        COMPARE_BODY(func_80083AE0, base, 2000, check, {}, 1, kInteger) ||
        COMPARE_BODY(func_80083BDC, base, 3000, table, {}, 1, kInteger) ||
        COMPARE_BODY(func_800849C4, base, 1500, links, kPositiveLinks, 1, kInteger) ||
        COMPARE_BODY(func_80084B78, base, 4000, count, kPositiveCount, 1, kInteger) ||
        COMPARE_BODY(func_80084300, base, 4000, file_system, kFirstBank, 1, kInteger) ||
        // The original tests the result of the repair twice.
        COMPARE_BODY(func_8007A8A0, base, 2500, open_pak, {0x80079d8c}, 1, kInteger) ||
        COMPARE_BODY(func_8007B9E0, base, 1500, format, kLoaded, 1, kInteger);
}
