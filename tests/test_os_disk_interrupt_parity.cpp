// Disk drive interrupts: guest/os/disk_interrupt.c against the original ROM words.
#include "mips_parity.h"
using namespace mips;

namespace {
constexpr uint32_t kReady = 0x8008d1b8u, kNoThreads = 0x8008d1b0u, kEvent = 0x8011c5f0u;
constexpr uint32_t kDrive = 0x80300000u, kTransfer = kDrive + 0x14, kBlocks = kTransfer + 0x18, kBlockSize = 0x24;
constexpr uint32_t kThread = 0x80310000u, kQueue = 0x80311000u, kMessages = 0x80312000u, kCorrection = 0x80313000u;

// The bus gets free after a few reads. Drive status and error bits are drawn one by one.
uint32_t device(Machine& m, uint32_t a) {
    if (a == 0xa4600010u) return m.random.next() << 3 | (m.random.chance(60) ? 0 : m.random.below(4) & (m.random.chance(80) ? 2 : 3));
    uint32_t v = m.random.next() & 0x00ffffffu;
    if (a == 0xa5000508u) {
        if (m.random.chance(10)) v |= 0x02000000u;
        if (m.random.chance(10)) v |= 0x08000000u;
        if (m.random.chance(30)) v |= 0x10000000u;
        if (m.random.chance(50)) v |= 0x40000000u;
    } else if (a == 0xa5000510u) {
        if (m.random.chance(20)) v |= 0x02000000u;
    } else m.stop("unexpected device read", a);
    return v;
}
std::vector<uint32_t> drive(Machine& m, Random& random, unsigned) {
    m.device = device;
    m.services[0x8007da50u] = [](Machine& at) { at.call("copy", 5); at.result(at.random.next()); };
    m.services[0x8007ce5cu] = [](Machine& at) { at.call("add thread", 2); at.set_word(at.arg(0), at.arg(1)); };
    m.services[0x8007cea4u] = [](Machine& at) {
        at.call("take thread", 1);
        const uint32_t first = at.word(at.arg(0));
        at.set_word(at.arg(0), at.word(first));
        at.result(first);
    };
    m.set_word(0x8008d090u, random.chance(50) ? 0x003fff01u : random.next());
    m.set_word(0x8011ca44u, kDrive);
    for (uint32_t o = 0; o < 0x90; o += 4) m.set_word(kDrive + o, random.next());
    m.set_word(kTransfer, random.pick({0, 0, 0, 0, 0, 0, 1, 1, 1, 2, 3, 0xffffffffu}));
    const uint32_t mode = random.pick({1, 2, 2, 3, 0, 0xffffu});
    m.set_half(kTransfer + 4, mode);
    m.set_half(kTransfer + 6, random.below(2));
    m.set_word(kTransfer + 8, random.pick({0xffffffffu, 0xffffffffu, 0, 1, 17, 18, 21, 82, 83, 84, 85, 86, 87, 87, 88, 169, 170,
                                          mode * 85 - 1, mode * 85, random.next()}));
    for (uint32_t i = 0; i < 2; ++i) {
        const uint32_t at = kBlocks + i * kBlockSize;
        m.set_word(at + 8, kCorrection + i * 0x100);
        m.set_word(at + 0xc, 4 * random.below(64));
        m.set_word(at + 0x10, random.chance(8) ? random.pick({66, 100, 100, 0xffffffffu, 0xffffffefu, 0x7ffffff0u}) : random.below(7));
        for (uint32_t o = 0; o < 16; o += 4) m.set_word(kCorrection + i * 0x100 + o, 0);
        if (random.chance(50)) m.set_word(kCorrection + i * 0x100 + 4 * random.below(4), 1u << random.below(32));
    }
    if (random.chance(5)) {             // a test read with far more bad sectors than can be corrected
        m.set_word(kTransfer, 0);
        m.set_half(kTransfer + 4, 3);
        m.set_word(kTransfer + 8, static_cast<uint32_t>(random.between(80, 86)));
        m.set_word(kBlocks + 0x10, 70);
        m.set_word(kBlocks + kBlockSize + 0x10, 70);
    }
    // The queue of the event, with or without room and a waiting thread.
    m.set_word(kEvent, random.chance(15) ? 0 : kQueue);
    m.set_word(kEvent + 4, random.next());
    const int capacity = random.between(1, 8);
    m.set_word(kQueue, random.chance(50) ? kThread : kNoThreads);
    m.set_word(kThread, kNoThreads);
    m.set_word(kQueue + 4, kNoThreads);
    m.set_word(kQueue + 8, static_cast<uint32_t>(random.between(0, capacity)));
    m.set_word(kQueue + 0xc, random.below(static_cast<unsigned>(capacity)));
    m.set_word(kQueue + 0x10, static_cast<uint32_t>(capacity));
    m.set_word(kQueue + 0x14, kMessages);
    if (random.chance(3)) {             // no real queue, but the compiler checks for this divisor
        m.set_word(kQueue + 8, 0xfffffffbu);
        m.set_word(kQueue + 0x10, 0xffffffffu);
    }
    return {};
}
}  // namespace

int main(int argc, char** argv) {
    const Suite suite(argc, argv);
    int failed = 0;
    failed |= suite.compare("func_80085290", 20000, drive, {}, kInteger);
    failed |= suite.compare("func_80085934", 2000, drive);
    // A capacity of 0 traps, and so does the lowest integer divided by -1.
    failed |= suite.compare("func_80085A1C", 4000, drive, {0x80084e94u, 0x80084eacu});
    return failed;
}
