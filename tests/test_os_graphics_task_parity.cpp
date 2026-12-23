// RSP tasks and RDP lists: guest/os/graphics_task.c against the original ROM words.
#include "mips_parity.h"
using namespace mips;

constexpr uint32_t kTask = 0x80300000u, kYielded = 0x80310000u;

static std::vector<uint32_t> task(Machine& m, Random& random, unsigned) {
    m.services[0x80078d50u] = [](Machine& at) { at.call("physical address", 1); at.result(at.random.next() & 0x00ffffff); };
    m.services[0x80074e60u] = [](Machine& at) { at.call("write back cache", 2); };
    m.services[0x80085940u] = [](Machine& at) {
        at.call("copy", 3);
        for (uint32_t i = 0; i < at.arg(2); ++i) at.set_byte(at.arg(1) + i, static_cast<uint32_t>(at.byte(at.arg(0) + i)));
        at.result(at.arg(1));
    };
    m.device = [](Machine& at, uint32_t address) {
        uint32_t value = at.random.next();
        if (address == 0xa4040010u) {
            value = (value & ~0x1du) | (at.random.chance(70) ? 1 : 0);
            if (at.random.chance(30)) value |= 4u << at.random.below(3);
        } else if (address == 0xa410000cu) {
            value &= ~0x101u;
            if (at.random.chance(30)) value |= 0x100;
            if (at.random.chance(40)) value |= 1;
        }
        return value;
    };
    for (uint32_t i = 0; i < 0x40; i += 4) {
        m.set_word(kTask + i, random.next());
        // Any address may be 0, which means there is no such buffer.
        if (i >= 0x10 && random.chance(25)) m.set_word(kTask + i, 0);
    }
    m.set_word(kTask + 4, random.below(8) | (random.chance(20) ? 0x100 : 0));
    m.set_word(kTask + 0x38, kYielded + 0x10 * random.below(16));
    if (random.chance(25)) m.set_word(kTask + 0x38, 0);
    for (uint32_t i = 0xbf0; i < 0xd00; i += 4) m.set_word(kYielded + i, random.next()), m.set_word(kRam + i, random.next());
    return {kTask};
}
static std::vector<uint32_t> registers(Machine& m, Random& random, unsigned index) {
    task(m, random, index);
    return {random.pick({0, 1, 1, 0, 0x04001000, 2}), random.next(), random.next(), random.next()};
}

int main(int argc, char** argv) {
    const Suite suite(argc, argv);
    int bad = suite.compare("func_8007F300", 1000, task, {}, kInteger);
    bad |= suite.compare("osSpTaskLoad", 3000, task);
    bad |= suite.compare("osSpTaskStartGo", 300, task);
    bad |= suite.compare("osSpTaskYield", 50, task);
    bad |= suite.compare("osSpTaskYielded", 1000, task, {}, kInteger);
    bad |= suite.compare("func_8007F5F0", 1000, registers, {}, kInteger);
    bad |= suite.compare("func_80086530", 50, registers, {}, kInteger);
    bad |= suite.compare("func_80086850", 50, registers);
    bad |= suite.compare("func_80086860", 300, registers, {}, kInteger);
    bad |= suite.compare("func_800868A0", 600, registers, {}, kInteger);
    bad |= suite.compare("func_80086930", 300, registers, {}, kInteger);
    bad |= suite.compare("func_80086960", 300, registers, {}, kInteger);
    return bad;
}
