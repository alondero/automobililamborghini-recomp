// The cartridge bus: guest/os/cartridge.c against the original ROM words. The
// thread never ends, so a stand-in returns to the caller after some requests.
#include "mips_parity.h"
using namespace mips;

constexpr uint32_t kManager = 0x8008d0a0u, kRequests = 0x80300000u, kDevices = 0x80301000u, kQueue = 0x80310000u;
constexpr uint32_t kCommands = 0x80310100u, kEvents = 0x80310200u, kBus = 0x8011ca58u, kThreads = 0x80320000u;
constexpr uint32_t kStart = 0x80120000u, kStartDevice = 0x80120004u, kLeft = 0x80330000u;
constexpr uint32_t kRomDevice = 0x8011c950u, kDiskDevice = 0x8011c9d0u;
constexpr uint32_t kDeviceStride = 0x80;

static void fill(Machine& m, Random& random, uint32_t at, uint32_t size) {
    for (uint32_t i = 0; i < size; i += 4) m.set_word(at + i, random.next());
}
static void device(Machine& m, Random& random, uint32_t at) {
    fill(m, random, at, 0x74);
    m.set_byte(at + 4, random.pick({0, 2, 2}));
    for (uint32_t i = 5; i < 9; ++i) m.set_byte(at + i, random.pick({3, 6, 0x40, 0xff}));
    m.set_byte(at + 9, random.below(2));
    m.set_word(at + 0xc, random.pick({0xb0000000u, 0xa5000000u, 0xa8000000u}));
    m.set_word(at + 0x14, random.pick({0, 0, 1, 2}));
    m.set_half(at + 0x18, random.below(4));
    m.set_half(at + 0x1a, random.below(2));
    m.set_word(at + 0x2c, random.pick({0, 0, 4, 29, 29}));
    m.set_word(at + 0x50, random.pick({0, 4, 29, 29}));
}

static void receive(Machine& m) {
    m.call("receive", 3);
    const uint32_t queue = m.arg(0);
    uint32_t message = m.random.next();
    if (queue == kCommands) {
        const uint32_t left = m.word(kLeft);
        m.set_word(kLeft, left - 1);
        if (left == 0) {
            m.r[31] = Machine::sign(kReturn);
            return;
        }
        message = kRequests + 0x20 * m.random.below(16);
    } else if (queue == kEvents) {
        // The drive's interrupt handler has moved on.
        for (uint32_t i = 0; i < 4; ++i) {
            const uint32_t at = kDevices + i * kDeviceStride;
            if (m.random.chance(50)) m.set_half(at + 0x1a, m.random.below(2));
            if (m.random.chance(70)) m.set_word(at + 0x2c, m.random.pick({0, 0, 4, 29}));
            if (m.random.chance(70)) m.set_word(at + 0x50, m.random.pick({0, 0, 4, 29}));
        }
    }
    m.set_word(m.arg(1), message);
    m.result(0);
}

static void machine(Machine& m, Random& random) {
    m.services[0x8007d4e0u] = [](Machine& at) { at.call("interrupts off", 0); at.result(at.random.below(2)); };
    m.services[0x8007d500u] = [](Machine& at) { at.call("interrupts back", 1); };
    m.services[0x80074450u] = receive;
    m.services[0x80074ee0u] = [](Machine& at) { at.call("send", 3); at.result(at.random.chance(70) ? 0 : 0xffffffffu); };
    m.services[0x80078d50u] = [](Machine& at) { at.call("physical address", 1); at.result(at.random.next() & 0x00ffffff); };
    m.services[0x8007d440u] = [](Machine& at) {
        at.call("clear", 2);
        for (uint32_t i = 0; i < at.arg(1); ++i) at.set_byte(at.arg(0) + i, 0);
    };
    m.services[0x8007d890u] = [](Machine& at) { at.call("create bus queue", 0); };
    m.services[0x80073390u] = [](Machine& at) { at.call("start thread", 1); };
    m.services[0x8007cea4u] = [](Machine& at) { at.call("take thread", 1); at.result(at.word(at.arg(0))); };
    m.services[0x8007cd5cu] = [](Machine& at) {
        at.call("give up processor", 1);
        if (at.arg(0) == kQueue + 4 && at.random.chance(70)) at.set_word(kQueue + 8, at.word(kQueue + 0x10) - 1);
    };
    m.services[kStart] = [](Machine& at) { at.call("start", 4); at.result(at.random.chance(75) ? 0 : 0xffffffffu); };
    m.services[kStartDevice] = [](Machine& at) { at.call("start device", 5); at.result(at.random.chance(75) ? 0 : 0xffffffffu); };
    m.device = [](Machine& at, uint32_t address) {
        const uint32_t value = at.random.next();
        return address == 0xa4600010u ? (value & ~3u) | (at.random.chance(65) ? 0 : at.random.below(4)) : value;
    };
    m.set_word(0x80000308u, random.chance(70) ? 0xb0000000u : 0xb0000000u + (random.next() & 0x0ff00000u));
    m.set_word(0x8008d090u, random.next());
    m.set_word(0x8008d1c0u, kThreads);
    m.set_half(kThreads + 0x10, random.next());
    m.set_word(0x8008d1d0u, random.below(2));
    const uint32_t manager[] = {random.chance(80) ? 1u : 0u, kThreads, kCommands, kEvents, kBus, kStart, kStartDevice};
    for (uint32_t i = 0; i < 7; ++i) m.set_word(kManager + 4 * i, manager[i]);
    for (uint32_t i = 0; i < 4; ++i) device(m, random, kDevices + i * kDeviceStride);
    device(m, random, kRomDevice);
    fill(m, random, kDiskDevice, 0x78);
    m.set_word(0x8008d0bcu, random.pick({0, kRomDevice, kDiskDevice, kDevices}));
    for (uint32_t i = 0; i < 2; ++i) m.set_word(0x8008d0c0u + 4 * i, kDevices + random.below(4) * kDeviceStride);
}

static std::vector<uint32_t> thread(Machine& m, Random& random, unsigned) {
    machine(m, random);
    for (uint32_t i = 0; i < 16; ++i) {
        const uint32_t at = kRequests + i * 0x20;
        fill(m, random, at, 0x20);
        m.set_half(at, random.chance(85) ? random.pick({10, 11, 12, 15, 16}) : random.pick({0, 9, 13, 14, 17, 0x100b}));
        m.set_word(at + 0x14, random.chance(35) ? 0 : kDevices + random.below(4) * kDeviceStride);
    }
    m.set_word(kLeft, 12);
    return {kManager};
}
static std::vector<uint32_t> start(Machine& m, Random& random, unsigned) {
    machine(m, random);
    fill(m, random, kRequests, 0x20);
    return {kRequests, random.pick({0, 1, 1, 2, 0xffffffffu}), random.pick({0, 1, 2}), random.next(), random.next(), random.next(), random.next()};
}
static std::vector<uint32_t> front(Machine& m, Random& random, unsigned) {
    machine(m, random);
    const uint32_t capacity = 1 + random.below(8);
    const uint32_t queue[] = {kThreads, kThreads + 0x200, random.chance(40) ? capacity : random.below(capacity), random.below(capacity), capacity, 0x80311000u};
    for (uint32_t i = 0; i < 6; ++i) m.set_word(kQueue + 4 * i, queue[i]);
    if (random.chance(3)) {  // no real queue: only the original's division check can tell
        m.set_word(kQueue + 8, 0xfffffff0u);
        m.set_word(kQueue + 0x10, 0xffffffffu);
    }
    m.set_word(kThreads, random.below(2) ? 0x80320400u : 0);
    fill(m, random, 0x80311000u, 0x20);
    return {kQueue, random.next(), random.pick({0, 1, 1, 2})};
}
static std::vector<uint32_t> transfer(Machine& m, Random& random, unsigned) {
    machine(m, random);
    return {random.pick({0, 1, 0, 1, 2, 0xffffffffu}), random.next() & 0x03ffffffu, random.next(), random.next()};
}
static std::vector<uint32_t> device_transfer(Machine& m, Random& random, unsigned) {
    machine(m, random);
    return {kDevices + random.below(4) * kDeviceStride, random.pick({0, 1, 0, 1, 2, 0xffffffffu}), random.next() & 0x03ffffffu, random.next(), random.next()};
}
static std::vector<uint32_t> word_access(Machine& m, Random& random, unsigned) {
    machine(m, random);
    return {kDevices + random.below(4) * kDeviceStride, 4 * random.below(0x400000), 0x80330010u};
}
static std::vector<uint32_t> rom_word(Machine& m, Random& random, unsigned) {
    machine(m, random);
    return {4 * random.below(0x400000), 0x80330010u};
}
static std::vector<uint32_t> any(Machine& m, Random& random, unsigned) {
    machine(m, random);
    return {random.next()};
}

int main(int argc, char** argv) {
    const Suite suite(argc, argv);
    int bad = suite.compare("func_8007DD20", 300, rom_word, {}, kInteger);
    bad |= suite.compare("func_8007E2A0", 300, any, {}, kInteger);
    bad |= suite.compare("func_8007E390", 300, any, {}, kInteger);
    bad |= suite.compare("osPiStartDma", 1500, start, {}, kInteger);
    bad |= suite.compare("func_8007FBF0", 100, any, {}, kInteger);
    bad |= suite.compare("func_8007FAA0", 2000, front, {0x8007ef60, 0x8007ef78}, kInteger);
    bad |= suite.compare("func_8007E4E0", 100, any);
    bad |= suite.compare("func_8007E524", 50, any);
    bad |= suite.compare("func_8007E570", 800, transfer, {}, kInteger);
    bad |= suite.compare("func_8007E650", 2000, device_transfer, {}, kInteger);
    bad |= suite.compare("func_80085FD0", 400, word_access, {}, kInteger);
    bad |= suite.compare("func_80086020", 400, word_access, {}, kInteger);
    bad |= suite.compare("func_80085F70", 300, any);
    bad |= suite.compare("func_80086070", 300, any);
    bad |= suite.compare("func_800860C0", 100, any);
    bad |= suite.compare("func_8007E880", 3000, thread);
    return bad;
}
