// USA asset unpacker parity against its generated ROM oracle. The streams are
// generated token by token, and the packed files of the ROM are unpacked too.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_80068390);

constexpr uint32_t kTarget = 0x80300000u;
static std::vector<uint8_t> source;     // what the DMA stand-in reads
static uint32_t source_start;
static std::vector<uint8_t> rom;
static std::vector<uint32_t> files;     // packed files in the ROM

extern "C" void func_80008E08(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t from = low(ctx->r4), to = low(ctx->r5), size = low(ctx->r6);
    record("load", rdram, {from, to, size});
    for (uint32_t i = 0; i < size; ++i) {
        const size_t at = static_cast<size_t>(from - source_start) + i;
        byte(rdram, to + i, at < source.size() ? source[at] : 0x5a);
    }
}

// Writes flag bits and bytes in the order the original reads them.
struct Writer {
    std::vector<uint8_t>& out;
    size_t flags;
    int used = 0;
    explicit Writer(std::vector<uint8_t>& o) : out(o), flags(o.size()) { out.resize(flags + 2); }
    void bit(bool value) {
        if (value) out[flags + static_cast<size_t>(used / 8)] |= static_cast<uint8_t>(1 << (used % 8));
        if (++used < 16) return;
        used = 0;
        flags = out.size();
        out.resize(flags + 2);
    }
    void bits(Random& random, int count) { while (count-- > 0) bit(random.chance(50)); }
    void value(uint32_t v) { out.push_back(static_cast<uint8_t>(v)); }
};

static void write_match(Writer& w, Random& random) {
    const bool far = random.chance(70);
    w.bit(false);
    w.bit(far);
    if (!far) {
        const bool three_bits = random.chance(60);
        w.value(random.below(three_bits ? 256 : 255));
        w.bit(three_bits);
        if (three_bits) w.bits(random, 3);
        return;
    }
    w.value(random.below(256));
    w.bits(random, 1);
    const bool nearest = random.chance(30);
    w.bit(nearest);
    for (int i = 0; !nearest && i < 3; ++i) {
        const bool stop = random.chance(35);
        w.bit(stop);
        if (stop) break;
        w.bits(random, 1);
    }
    for (int i = 0; i < 4; ++i) {
        const bool stop = random.chance(30);
        w.bit(stop);
        if (stop) return;
    }
    const bool seven = random.chance(35);
    w.bit(seven);
    if (seven) return w.bits(random, 1);
    const bool byte_length = random.chance(40);
    w.bit(byte_length);
    if (byte_length) w.value(random.below(256));
    else w.bits(random, 3);
}

static std::vector<uint32_t> stream(uint8_t* rdram, Random& random, unsigned index) {
    for (uint32_t i = 0; i < 0x100; i += 4) word(rdram, kTarget - 0x80 + i, random.next());
    if (index < files.size()) {
        source = rom;
        source_start = 0;
        return {files[index], kTarget, 0};
    }
    source.clear();
    source_start = 0x100000u + random.below(64) * 16;
    static const uint8_t magic[] = {0x9d, 0x89, 'd', 'l', 'z'};
    const bool header = random.chance(50);
    if (header) {
        for (int i = 0; i < 17; ++i) source.push_back(static_cast<uint8_t>(random.next()));
        std::copy(std::begin(magic), std::end(magic), source.begin() + 4);
    }
    Writer writer(source);
    if (!header) {      // literals that look like a part of the header
        const int alike = random.between(0, 3);
        for (int i = 0; i < 8; ++i) {
            writer.bit(true);
            writer.value(i >= 2 && i - 2 < alike ? magic[i - 2] : 0x20u + random.below(64));
        }
    }
    const int tokens = random.between(0, 1500);
    for (int i = 0; i < tokens; ++i) {
        if (random.chance(50)) {
            writer.bit(true);
            writer.value(random.below(256));
        } else {
            write_match(writer, random);
        }
    }
    writer.bit(false);
    writer.bit(false);
    writer.value(255);
    writer.bit(false);
    const int limit = random.chance(40) ? random.between(1, 8000) : random.pick({0, -1, 0x100000});
    return {source_start, kTarget, static_cast<uint32_t>(limit)};
}

int main(int argc, char** argv) {
    rom = read_rom(argc, argv);
    const uint8_t magic[] = {0x9d, 0x89, 'd', 'l', 'z'};
    for (auto at = rom.begin() + 4;; ++at) {
        at = std::search(at, rom.end(), std::begin(magic), std::end(magic));
        if (at == rom.end()) break;
        files.push_back(static_cast<uint32_t>(at - rom.begin()) - 4);
    }
    std::cout << files.size() << " packed files in the ROM\n";
    if (files.empty()) return 1;
    const auto base = base_image(rom);
    return COMPARE_BODY(func_80068390, base, 2000, stream, {
        // Bit 7 of the offset's high byte is clear. It starts at 0xFF and is
        // shifted left at most three times, so it stays set.
        0x800684f9, 0x80068539, 0x800685ed, 0x8006862d, 0x80068781, 0x800687c1}, 1, true);
}
