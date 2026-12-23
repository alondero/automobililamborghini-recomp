// USA Controller Pak note parity against its generated ROM oracle. The block
// and page table transfers work on a Pak kept in guest RAM, so the final
// contents of the Pak are compared too.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_8007B130);
PARITY_BODY(func_8007B1F0);
PARITY_BODY(func_8007B340);
PARITY_BODY(func_8007B490);
PARITY_BODY(func_8007BDE0);
PARITY_BODY(func_8007BFA0);
PARITY_BODY(func_8007C424);
PARITY_BODY(func_8007C688);
PARITY_BODY(func_8007C750);
PARITY_BODY(func_8007C84C);
PARITY_BODY(func_8007CC50);
PARITY_BODY(func_8007CF30);
PARITY_BODY(func_8007D168);

namespace {
constexpr uint32_t kImage = 0x80500000u, kBankSize = 0x8000u, kSelected = 0x804ffff0u;
constexpr uint32_t kPak = 0x80110f50u, kQueue = 0x80112658u, kPort = 3;
constexpr uint32_t kTable = 0x80300000u, kOut = 0x80300200u, kName = 0x80300300u, kExtension = 0x80300340u, kData = 0x80310000u;
// Set by each case.
unsigned fault_at, fault_end, bad_record;   // bad_record: which write to a page table or the note list fails
uint32_t fault_code, same_pak;

uint32_t portable(uint32_t a) { return a >= 0x807fe000u && a < 0x807ff000u ? 0x57ac0000u : a; }
int get_byte(uint8_t* rdram, uint32_t a) { return MEM_BU(0, address(a)); }
void log(const char* name, uint8_t* rdram, std::vector<uint32_t> arguments) {
    for (uint32_t& a : arguments) a = portable(a);
    uint64_t hash = 0;
    for (uint32_t a = kPak; a < kPak + 0x68; a += 4) hash = (hash ^ static_cast<uint32_t>(get_word(rdram, a))) * 0x100000001b3ull;
    calls.push_back({name, hash, std::move(arguments)});
}
void log_block(uint8_t* rdram, uint32_t from, uint32_t size) {
    for (uint32_t i = 0; i < size; i += 2)
        calls.back().arguments.push_back(static_cast<uint32_t>(get_byte(rdram, from + i) << 8 | get_byte(rdram, from + i + 1)));
}
// Locals that the original never sets hold the same bytes for both versions.
void fill_stack(uint8_t* rdram, uint32_t value) {
    for (uint32_t a = 0x807fe000u; a < 0x807ff000u; a += 4) word(rdram, a, value);
}
bool failed(recomp_context* ctx) {
    ctx->r2 = 0;
    const auto record = [](const Call& c) {
        return (c.service == "table" && c.arguments[2] == 1) || (c.service == "write" && c.arguments[2] < 0x90);
    };
    const bool bad = bad_record && record(calls.back()) &&
                     static_cast<unsigned>(std::count_if(calls.begin(), calls.end(), record)) == bad_record;
    if (!bad && (calls.size() < fault_at || calls.size() >= fault_end)) return false;
    ctx->r2 = address(fault_code);
    return true;
}
struct Image {
    uint8_t* rdram;
    int banks;
    int first_page() const { return banks * 2 + 3; }
    uint32_t block(int bank, uint32_t number) const { return kImage + static_cast<uint32_t>(bank) * kBankSize + (number & 0x3ff) * 32; }
    uint32_t table(int bank) const { return block(0, 8 + static_cast<uint32_t>(bank) * 8); }
    uint32_t link(int page) const { return table(page >> 8) + static_cast<uint32_t>(page & 255) * 2; }
    uint32_t note(int index) const { return block(0, 8 + static_cast<uint32_t>(banks) * 16 + static_cast<uint32_t>(index)); }
};
uint32_t block_address(uint8_t* rdram, uint32_t block) {
    return Image{rdram, 1}.block(get_word(rdram, kSelected) % 4, block);
}
}  // namespace

extern "C" {
void func_80083210(uint8_t* rdram, recomp_context* ctx) {
    log("sum", rdram, {low(ctx->r4), low(ctx->r5)});
    uint32_t sum = 0;
    for (uint32_t i = 0; i < low(ctx->r5); ++i) sum += static_cast<uint32_t>(get_byte(rdram, low(ctx->r4) + i));
    ctx->r2 = sum & 0xffff;
}
void func_80083AE0(uint8_t* rdram, recomp_context* ctx) {
    log("same pak", rdram, {low(ctx->r4)});
    if (!failed(ctx)) ctx->r2 = address(same_pak);
}
void func_80083BDC(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t write = low(ctx->r6) & 0xff, bank = low(ctx->r7) & 0xff, at = low(ctx->r5);
    log("table", rdram, {low(ctx->r4), at, write, bank});
    const uint32_t stored = Image{rdram, 1}.table(static_cast<int>(bank % 4));
    if (write == 1) log_block(rdram, at, 256);
    // Tables that are asked for this often belong to a chain that never ends.
    if (std::count_if(calls.begin(), calls.end(), [](const Call& c) { return c.service == "table"; }) > 60) {
        ctx->r2 = 4;
        return;
    }
    if (failed(ctx)) return;
    if (write == 1) byte(rdram, at + 1, 0x77);
    for (uint32_t i = 0; i < 256; ++i) {
        if (write == 1) byte(rdram, stored + i, get_byte(rdram, at + i));
        else byte(rdram, at + i, get_byte(rdram, stored + i));
    }
}
void func_80083EFC(uint8_t* rdram, recomp_context* ctx) {
    log("bank", rdram, {low(ctx->r4)});
    if (!failed(ctx)) word(rdram, kSelected, static_cast<uint32_t>(MEM_BU(0x65, ctx->r4)));
}
void func_80083F70(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t block = low(ctx->r6) & 0xffff;
    log("read", rdram, {low(ctx->r4), low(ctx->r5), block, low(ctx->r7)});
    if (failed(ctx)) return;
    for (uint32_t i = 0; i < 32; ++i) byte(rdram, low(ctx->r7) + i, get_byte(rdram, block_address(rdram, block) + i));
}
void func_80084EE0(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t block = low(ctx->r6) & 0xffff, from = low(ctx->r7);
    log("write", rdram, {low(ctx->r4), low(ctx->r5), block, from, stacked(rdram, ctx, 0x10)});
    log_block(rdram, from, 32);
    if (failed(ctx)) return;
    for (uint32_t i = 0; i < 32; ++i) byte(rdram, block_address(rdram, block) + i, get_byte(rdram, from + i));
}
}

namespace {
struct Options {
    int used = 0;           // percent of pages that other notes hold
    int notes = 35;         // percent of entries with a note
    int damage = 0;         // percent of notes whose chain ends badly
    int longest = 6;
};

Image pak(uint8_t* rdram, Random& random, const Options& options) {
    const Image p{rdram, random.pick({1, 1, 2, 3, 4})};
    for (uint32_t a = kPak; a < kPak + 0x68; a += 4) word(rdram, a, random.next());
    word(rdram, kPak, random.chance(95) ? random.next() | 1 : random.next() & ~1u);
    word(rdram, kPak + 4, kQueue);
    word(rdram, kPak + 8, kPort);
    word(rdram, kPak + 0x50, random.chance(95) ? 16 : 0);
    word(rdram, kPak + 0x54, 8);
    word(rdram, kPak + 0x58, static_cast<uint32_t>(8 + p.banks * 8));
    word(rdram, kPak + 0x5c, static_cast<uint32_t>(8 + p.banks * 16));
    word(rdram, kPak + 0x60, static_cast<uint32_t>(p.first_page()));
    byte(rdram, kPak + 0x64, p.banks);
    const int bank = random.chance(60) ? 0 : static_cast<int>(random.below(static_cast<unsigned>(p.banks)));
    byte(rdram, kPak + 0x65, bank);
    word(rdram, kSelected, static_cast<uint32_t>(bank));
    for (uint32_t i = 0; i < 16; i += 4) word(rdram, kName + i, 0x11111111u * random.below(3));
    word(rdram, kExtension, 0x01010101u * random.below(3));

    for (int b = 0; b < p.banks; ++b)
        for (int page = 0; page < 128; ++page)
            half(rdram, p.table(b) + static_cast<uint32_t>(page) * 2,
                 page < (b ? 1 : p.first_page()) ? 0 : random.chance(static_cast<unsigned>(options.used)) ? 1 : 3);
    const auto free_page = [&](int near) {
        for (int tries = 0; tries < 200; ++tries) {
            const int b = near >= 0 && random.chance(75) ? near : static_cast<int>(random.below(static_cast<unsigned>(p.banks)));
            const int page = random.between(b ? 1 : p.first_page(), 127);
            if (get_half(rdram, p.table(b) + static_cast<uint32_t>(page) * 2) == 3) return b << 8 | page;
        }
        return -1;
    };
    for (int i = 0; i < 16; ++i) {
        const uint32_t at = p.note(i);
        for (uint32_t k = 0; k < 32; k += 4) word(rdram, at + k, 0);
        if (!random.chance(static_cast<unsigned>(options.notes))) continue;
        for (uint32_t k = 8; k < 32; k += 4) word(rdram, at + k, random.next());
        word(rdram, at, random.chance(95) ? 0x4e4c4345u + random.below(2) : 0);
        half(rdram, at + 4, random.chance(95) ? 0x3441 + static_cast<int>(random.below(2)) : 0);
        if (random.chance(60)) word(rdram, at + 12, static_cast<uint32_t>(get_word(rdram, kExtension)));
        if (random.chance(60)) for (uint32_t k = 0; k < 16; k += 4) word(rdram, at + 16 + k, static_cast<uint32_t>(get_word(rdram, kName + k)));
        int page = free_page(-1);
        if (page < 0) { half(rdram, at + 6, 1); continue; }
        half(rdram, at + 6, page);
        half(rdram, p.link(page), 1);
        for (int more = random.between(0, options.longest); more > 0; --more) {
            const int next = free_page(page >> 8);
            if (next < 0) break;
            half(rdram, p.link(page), next);
            half(rdram, p.link(next), 1);
            page = next;
        }
        if (random.chance(static_cast<unsigned>(options.damage)))
            half(rdram, p.link(page), random.pick({0, 2, 3, 4, p.banks << 8 | 5, 0x100, 0xff7f}));
        if (random.chance(static_cast<unsigned>(options.damage)))
            half(rdram, at + 6, random.pick({0, 1, 2, 3, p.banks << 8 | 5, 0x100, 0xff7f, 0x80}));
    }
    for (int b = 0; b < p.banks; ++b)
        for (uint32_t i = 0; i < 64; i += 4) word(rdram, p.block(b, 8 * static_cast<uint32_t>(random.between(p.first_page(), 127))) + i, random.next());

    for (uint32_t i = 0; i < 0x40; i += 4) word(rdram, kOut + i, random.next());
    fill_stack(rdram, static_cast<uint32_t>(random.pick({0, -1, 0x00010001, 0x02020202})));
    same_pak = random.chance(90) ? 0 : static_cast<uint32_t>(random.pick({1, 2, 2, 4}));
    fault_at = fault_end = 0;
    bad_record = random.chance(15) ? 1 + random.below(4) : 0;
    fault_code = 4;
    return p;
}
void faults(Random& random, int percent, unsigned longest) {
    if (!random.chance(static_cast<unsigned>(percent))) return;
    fault_at = 1 + random.below(random.chance(50) ? 6 : longest);
    fault_end = fault_at + static_cast<unsigned>(random.pick({1, 1, 2, 9}));
    fault_code = static_cast<uint32_t>(random.pick({1, 2, 3, 4}));
}
void load_table(const Image& p, int bank) {
    for (uint32_t i = 0; i < 256; ++i) byte(p.rdram, kTable + i, get_byte(p.rdram, p.table(bank) + i));
    for (uint32_t i = 256; i < 512; i += 4) word(p.rdram, kTable + i, 0x55005500u);
}
int any_bank(const Image& p, Random& random) { return static_cast<int>(random.below(static_cast<unsigned>(p.banks))); }
uint32_t dirty(Random& random, int value, int bits) {     // the callee narrows it
    return static_cast<uint32_t>(value) | (random.chance(30) ? random.next() << bits : 0);
}
}  // namespace

static std::vector<uint32_t> label(uint8_t* rdram, Random& random, unsigned) {
    pak(rdram, random, {});
    if (random.chance(40)) byte(rdram, kPak + 0x2c + random.below(32), 0);
    faults(random, 10, 2);
    return {kPak, random.chance(5) ? 0 : kOut, kOut + 0x30};
}
static std::vector<uint32_t> totals(uint8_t* rdram, Random& random, unsigned) {
    pak(rdram, random, {static_cast<int>(random.below(100)), 60, 10, 2});
    if (random.chance(3)) byte(rdram, kPak + 0x64, 0);
    if (random.chance(3)) word(rdram, kPak + 0x60, static_cast<uint32_t>(random.pick({127, 128})));
    faults(random, 30, 18);
    return {kPak, kOut, kOut + 4};
}
static std::vector<uint32_t> state(uint8_t* rdram, Random& random, unsigned) {
    pak(rdram, random, {0, 80, random.pick({0, 0, 20, 60}), random.pick({1, 6, 20})});
    if (random.chance(5)) byte(rdram, kPak + 0x64, 0);
    faults(random, 20, 14);
    return {kPak, static_cast<uint32_t>(random.chance(95) ? random.between(0, 15) : random.pick({-1, 16, 100})), kOut};
}
static std::vector<uint32_t> find(uint8_t* rdram, Random& random, unsigned) {
    pak(rdram, random, {0, random.pick({20, 90}), 0, 1});
    faults(random, 20, 18);
    const bool blank = random.chance(20);
    return {kPak, blank ? 0 : dirty(random, 0x3441, 16), blank ? 0 : 0x4e4c4345u, random.chance(20) ? 0 : kName,
            random.chance(20) ? 0 : kExtension, kOut};
}
static std::vector<uint32_t> create(uint8_t* rdram, Random& random, unsigned) {
    const Image p = pak(rdram, random, {random.pick({0, 60, 90, 97, 100}), random.pick({0, 10, 40, 100}), 0, 3});
    // One bank without room, so the chain passes it.
    if (random.chance(40)) {
        const int full = any_bank(p, random);
        for (int page = full ? 1 : p.first_page(); page < 128; ++page) half(rdram, p.table(full) + static_cast<uint32_t>(page) * 2, 1);
    }
    const bool no_banks = random.chance(3);
    if (no_banks) byte(rdram, kPak + 0x64, 0);
    faults(random, 35, 90);
    int size = random.between(1, 3000);
    if (random.chance(25)) size = random.between(1, 40000);
    if (random.chance(10)) size = random.pick({0, -1, -255, -256, -1000, 256, 257});
    if (random.chance(25)) {    // exactly the free space, or a page more
        size = 0;
        for (int b = 0; b < p.banks; ++b)
            for (int page = b ? 1 : p.first_page(); page < 128; ++page) size += 256 * (get_half(rdram, p.table(b) + static_cast<uint32_t>(page) * 2) == 3);
        if (random.chance(30)) ++size;
    }
    if (no_banks && random.chance(70)) size = -1000;
    // The free space cannot be read, and what the stack holds in its place is
    // more than there is.
    if (random.chance(4)) {
        size = 32768 * 4;
        fault_at = 20;
        fault_end = 21;
        fill_stack(rdram, 0x02020202);
    }
    return {kPak, random.chance(4) ? 0x10000u : dirty(random, 0x3441, 16), random.chance(4) ? 0 : 0x4e4c4346u - random.chance(20) * 1u,
            kName, kExtension, static_cast<uint32_t>(size), kOut};
}
static std::vector<uint32_t> allocate(uint8_t* rdram, Random& random, unsigned) {
    const Image p = pak(rdram, random, {random.pick({0, 60, 90, 98, 100}), 10, 0, 3});
    if (random.chance(3)) word(rdram, kPak + 0x60, static_cast<uint32_t>(random.pick({127, 128})));
    faults(random, 30, 60);
    const int bank = any_bank(p, random);
    load_table(p, bank);
    return {kPak, kTable, static_cast<uint32_t>(random.chance(60) ? random.between(1, 8) : random.pick({0, -3, 50, 128, 200})),
            kOut, dirty(random, bank, 8), kOut + 4, kOut + 8};
}
static std::vector<uint32_t> clear_page(uint8_t* rdram, Random& random, unsigned) {
    const Image p = pak(rdram, random, {});
    faults(random, 60, 11);
    return {kPak, static_cast<uint32_t>(random.between(1, 127)), kOut, dirty(random, any_bank(p, random), 8)};
}
static std::vector<uint32_t> next_page(uint8_t* rdram, Random& random, unsigned) {
    const Image p = pak(rdram, random, {0, 80, 30, 6});
    faults(random, 20, 2);
    const int held = any_bank(p, random), from = any_bank(p, random);
    load_table(p, held);
    byte(rdram, kOut, random.chance(30) ? 0xff : held);
    const int page = random.between(p.first_page(), 127);
    half(rdram, kOut + 2, from << 8 | page);
    // Every kind of link that is not a page.
    if (random.chance(50))
        for (uint32_t table : {kTable, p.table(from)})
            half(rdram, table + static_cast<uint32_t>(page) * 2, random.pick({0, 1, 2, 3, 0x80, 0xff, 0x100, 0x17f, p.banks << 8 | 7, 0x300}));
    return {kPak, kOut, kTable, kOut + 2};
}
static std::vector<uint32_t> transfer(uint8_t* rdram, Random& random, unsigned) {
    const Image p = pak(rdram, random, {0, 85, random.pick({0, 0, 15}), random.pick({1, 8, 25})});
    for (int i = 0; i < 16; ++i)
        if (random.chance(60)) byte(rdram, p.note(i) + 8, get_byte(rdram, p.note(i) + 8) | 2);
    for (uint32_t i = 0; i < 0x200; i += 4) word(rdram, kData + i, random.next());
    faults(random, 25, 40);
    const int offset = random.chance(40) ? 0 : random.chance(90) ? static_cast<int>(random.below(120)) * 32 : random.pick({-32, 7, 33, -1});
    const int size = random.chance(90) ? static_cast<int>(1 + random.below(random.chance(50) ? 8 : 60)) * 32 : random.pick({0, -32, 31, 33});
    return {kPak, static_cast<uint32_t>(random.chance(96) ? random.between(0, 15) : random.pick({-1, 16})),
            dirty(random, random.pick({0, 0, 1, 1, 2}), 8), static_cast<uint32_t>(offset), static_cast<uint32_t>(size), kData + random.below(3) * 32};
}
static std::vector<uint32_t> remove_note(uint8_t* rdram, Random& random, unsigned) {
    pak(rdram, random, {0, 80, random.pick({0, 0, 30}), random.pick({1, 6, 20})});
    faults(random, 30, 120);
    return {kPak, random.chance(3) ? 0 : dirty(random, 0x3441, 16), random.chance(3) ? 0 : 0x4e4c4345u,
            random.chance(40) ? 0 : kName, random.chance(40) ? 0 : kExtension};
}
static std::vector<uint32_t> release(uint8_t* rdram, Random& random, unsigned) {
    const Image p = pak(rdram, random, {0, 80, 30, random.pick({1, 6, 20})});
    faults(random, 25, 60);
    const int bank = any_bank(p, random), note = static_cast<int>(random.below(16));
    load_table(p, bank);
    int page = get_half(rdram, p.note(note) + 6) & 255;
    if (random.chance(30)) page = random.between(1, 127);
    if (random.chance(20))
        half(rdram, kTable + static_cast<uint32_t>(page) * 2, random.pick({0, 1, 2, 3, 0x100, 0x1ff, 0x205, bank << 8 | 126, 0x7f}));
    return {kPak, kTable, dirty(random, page, 8), kOut, dirty(random, bank, 8), kOut + 2, static_cast<uint32_t>(random.pick({1, 1, 0, 2}))};
}
static std::vector<uint32_t> page_sum(uint8_t* rdram, Random& random, unsigned) {
    const Image p = pak(rdram, random, {});
    faults(random, 60, 18);
    return {kPak, dirty(random, random.between(1, 127), 8), kOut, dirty(random, any_bank(p, random), 8)};
}

// The offset and the size are known to be positive, and the size to hold a block.
static const std::set<uint32_t> kPositiveBlocks{0x8007be04, 0x8007be7c, 0x8007be91};
// A search that finds nothing has already ended the function.
static const std::set<uint32_t> kFound{0x8007c138};
// A link that passed the page test is never below the first page.
static const std::set<uint32_t> kPageLinks{0x8007c47d};

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    int bad = 0;
    bad |= COMPARE_BODY(func_8007B130, base, 1500, label, {}, 1, kInteger);
    bad |= COMPARE_BODY(func_8007B1F0, base, 1500, totals, {}, 1, kInteger);
    bad |= COMPARE_BODY(func_8007B340, base, 1500, totals, {}, 1, kInteger);
    bad |= COMPARE_BODY(func_8007B490, base, 4000, state, {}, 1, kInteger);
    bad |= COMPARE_BODY(func_8007BDE0, base, 3000, find, {}, 1, kInteger);
    bad |= COMPARE_BODY(func_8007BFA0, base, 4000, create, {}, 1, kInteger);
    bad |= COMPARE_BODY(func_8007C424, base, 3000, allocate, {}, 1, kInteger);
    bad |= COMPARE_BODY(func_8007C688, base, 1500, clear_page, {}, 1, kInteger);
    bad |= COMPARE_BODY(func_8007C750, base, 3000, next_page, {}, 1, kInteger);
    bad |= COMPARE_BODY(func_8007C84C, base, 4000, transfer, kPositiveBlocks, 1, kInteger);
    bad |= COMPARE_BODY(func_8007CC50, base, 3000, remove_note, kFound, 1, kInteger);
    bad |= COMPARE_BODY(func_8007CF30, base, 3000, release, kPageLinks, 1, kInteger);
    bad |= COMPARE_BODY(func_8007D168, base, 1500, page_sum, {}, 1, kInteger);
    return bad;
}
