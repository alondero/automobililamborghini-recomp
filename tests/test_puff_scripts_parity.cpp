// USA smoke puff parity against its generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_800139DC);
PARITY_BODY(func_80013F88);
PARITY_BODY(func_80031960);
PARITY_BODY(func_80031998);

constexpr uint32_t kPuffs = 0x800a4860u, kFree = 0x800b6738u, kNewest = 0x800b6748u;
constexpr uint32_t kPrograms = 0x80089714u, kCode = 0x80308000u, kCodeStride = 0x400;
constexpr int kPieces = 30, kScripts = 11, kLists = 3;

// A puff without a script stops the game for good. No fixture has one.
extern "C" void pause_self(uint8_t*) { std::abort(); }

static uint32_t puff(uint32_t list, int index) { return kPuffs + list * 0x780 + static_cast<uint32_t>(index * 0x40); }
static uint32_t u32(int value) { return static_cast<uint32_t>(value); }

static void lists(uint8_t* rdram, Random& random) {
    for (uint32_t at = kPuffs - 0x40; at < kPuffs + 3 * 0x780 + 0x40; at += 4) word(rdram, at, random.next());
    for (uint32_t at = 0x800b6730u; at < 0x800b6758u; at += 2) half(rdram, at, random.between(-1, 29));
    // Each list: used puffs from the newest to the oldest, then the free ones.
    for (uint32_t list = 0; list < kLists; ++list) {
        int order[kPieces];
        for (int i = 0; i < kPieces; ++i) order[i] = i;
        for (int i = kPieces - 1; i > 0; --i) std::swap(order[i], order[random.below(u32(i + 1))]);
        const int used = random.pick({0, 1, 2, 3, 30, 30, random.between(0, 30)});
        half(rdram, kNewest + list * 2, used ? order[0] : -1);
        half(rdram, kFree + list * 2, used < kPieces ? order[used] : -1);
        // One puff with none free cannot come from the pool of 30, but the original handles it.
        if (used == 1 && random.chance(50)) half(rdram, kFree + list * 2, -1);
        for (int i = 0; i < kPieces; ++i) {
            const bool first = i == 0 || i == used, last = i == kPieces - 1 || i == used - 1;
            half(rdram, puff(list, order[i]) + 2, first ? -1 : order[i - 1]);
            half(rdram, puff(list, order[i]) + 4, last ? -1 : order[i + 1]);
        }
    }
    for (const uint32_t at : {0x8009869cu, 0x800986d8u, 0x800986e8u, 0x800986f8u}) half(rdram, at, random.between(-3, 29));
    word(rdram, 0x800a2bb0, random.next());
    word(rdram, 0x800ce69c, random.next());
}

static std::vector<uint32_t> spawn(uint8_t* rdram, Random& random, unsigned) {
    lists(rdram, random);
    std::vector<uint32_t> arguments;
    arguments.push_back(random.below(kLists) | (random.chance(20) ? random.next() & 0xffff0000u : 0));
    for (int i = 0; i < 7; ++i) arguments.push_back(random.next());
    for (int i = 0; i < 3; ++i) arguments.push_back(bits(random.range(-5.0f, 5.0f)));
    return arguments;
}

static std::vector<uint32_t> release(uint8_t* rdram, Random& random, unsigned) {
    lists(rdram, random);
    const uint32_t list = random.below(kLists);
    int index = get_half(rdram, kNewest + list * 2);
    if (index < 0) index = 0;
    for (int steps = random.between(0, 30); steps > 0 && get_half(rdram, puff(list, index) + 4) >= 0; --steps)
        index = get_half(rdram, puff(list, index) + 4);
    return {list | (random.chance(20) ? random.next() & 0xffff0000u : 0), u32(index) & 0xffff};
}

// Commands without an end of the step.
static void plain(std::vector<uint32_t>& code, Random& random) {
    switch (random.between(0, 6)) {
    case 0: {
        const int waits[] = {1, 2, 3, 8, 8, 20, -1, 0};
        code.insert(code.end(), {6, (u32(random.pick(waits)) & 0xffff) | (random.chance(20) ? random.next() & 0xffff0000u : 0)});
        break;
    }
    case 1: code.insert(code.end(), {7, random.next()}); break;
    case 2: code.push_back(8); break;
    case 3: code.insert(code.end(), {11, random.next() >> 20, u32(-random.between(0, 900)), random.next()}); break;
    case 4: code.insert(code.end(), {15, random.chance(70) ? random.next() >> 12 : random.next()}); break;
    case 5: code.push_back(u32(random.pick({9, 10, 12, 13, 14, 16, 17, 18, 19}))); break;
    case 6: code.push_back(random.chance(50) ? 20 : random.next() | 0x80000000u); break;
    }
}

// Blocks of commands. Every block after the first may jump to the first one,
// which never jumps, or continue in a later script; so each step ends.
static void program(uint8_t* rdram, Random& random, int script, std::vector<uint32_t>& starts) {
    std::vector<uint32_t> code;
    const int blocks = random.between(1, 5);
    for (int block = 0; block < blocks; ++block) {
        starts.push_back(u32(static_cast<int>(code.size())));
        for (int i = random.between(0, 4); i > 0; --i) plain(code, random);
        if (block > 0 && random.chance(40)) {
            if (script + 1 < kScripts && random.chance(40))
                code.insert(code.end(), {3, u32(random.between(script + 1, kScripts - 1)) | (random.chance(20) ? 0x50000u : 0)});
            else
                code.insert(code.end(), {random.chance(50) ? 4u : 5u, 0});
        } else {
            // A hold keeps the old position, which would be another script's after a change.
            const uint32_t hold = script > 0 && block == 0 ? 0 : 1;
            code.push_back(block == blocks - 1 ? random.below(2) * hold : random.chance(70) ? 2 : random.below(2) * hold);
        }
    }
    const uint32_t at = kCode + u32(script) * kCodeStride;
    if (code.size() * 4 > kCodeStride) std::abort();
    for (size_t i = 0; i < code.size(); ++i) word(rdram, at + static_cast<uint32_t>(i) * 4, code[i]);
    word(rdram, kPrograms + u32(script) * 4, at);
}

static std::vector<uint32_t> scripts(uint8_t* rdram, Random& random, unsigned) {
    lists(rdram, random);
    const bool authored = random.chance(25);
    std::vector<uint32_t> starts[kScripts];
    if (!authored)
        for (int i = 0; i < kScripts; ++i) program(rdram, random, i, starts[i]);
    for (uint32_t list = 0; list < kLists; ++list)
        for (int i = 0; i < kPieces; ++i) {
            const uint32_t at = puff(list, i);
            const int script = random.between(0, kScripts - 1);
            half(rdram, at, script);
            const uint32_t code = static_cast<uint32_t>(get_word(rdram, kPrograms + u32(script) * 4));
            // An authored step starts after "wait": two set-up words, then five words each.
            half(rdram, at + 6, authored ? 7 + 5 * random.between(0, 4)
                                         : static_cast<int>(starts[script][random.below(static_cast<unsigned>(starts[script].size()))]));
            word(rdram, at + 0x0c, code);
            half(rdram, at + 8, random.pick({1, 2, 3, 8, 8, 0, -1}));
            half(rdram, at + 0xa, random.chance(30) ? -1 : random.chance(5) ? 0 : random.between(1, 9));
            for (uint32_t axis = 0; axis < 3; ++axis) word(rdram, at + 0x28 + axis * 4, random.chance(50) ? random.next() : u32(random.between(-200000, 200000)));
        }
    return {random.below(kLists) | (random.chance(20) ? random.next() & 0xffff0000u : 0)};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_800139DC, base, 4000, spawn, {}, 1, kInteger) |
           COMPARE_BODY(func_80013F88, base, 4000, release, {}) |
           COMPARE_BODY(func_80031960, base, 1500, scripts, {}) |
           // A puff without a script hangs the game. The end flag was cleared just before its test.
           COMPARE_BODY(func_80031998, base, 4000, scripts, {0x80030e1d, 0x80031179});
}
