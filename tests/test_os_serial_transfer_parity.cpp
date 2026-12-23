// Serial transfer and motor switch: guest/os/serial_transfer.c against the
// original ROM words.
#include "mips_parity.h"
using namespace mips;

constexpr uint32_t kRumble = 0x80110d68u, kBuffer = 0x8011c6d0u;

static std::vector<uint32_t> transfer(Machine& m, Random& random, unsigned) {
    m.services[0x80084660u] = [](Machine& at) { at.call("busy", 0); at.result(at.random.chance(20)); };
    m.services[0x80074e60u] = [](Machine& at) { at.call("write back", 2); };
    m.services[0x800750d0u] = [](Machine& at) { at.call("drop lines", 2); };
    m.services[0x80078d50u] = [](Machine& at) { at.call("physical address", 1); at.result(at.random.next()); };
    return {random.pick({0, 0, 1, 1, 2, 0xffffffffu}), 0x80000000u + 8 * random.below(0x80000)};
}
static std::vector<uint32_t> motor(Machine& m, Random& random, unsigned index) {
    transfer(m, random, index);
    m.services[0x8007eb10u] = [](Machine& at) { at.call("lock", 0); };
    m.services[0x8007eb54u] = [](Machine& at) { at.call("unlock", 0); };
    m.services[0x80074450u] = [](Machine& at) { at.call("receive", 3); at.result(0); };
    // The transfer itself runs. Its last step, dropping the cache lines of the
    // buffer, stands for the arrival of the answer.
    m.services[0x800750d0u] = [](Machine& at) {
        at.call("drop lines", 2);
        // An answer: the size with the interface's errors, and the checksum.
        for (uint32_t i = 0; i < 64; i += 4) at.set_word(kBuffer + i, at.random.next());
        for (uint32_t port = 0; port < 4; ++port) {
            at.set_byte(kBuffer + port + 2, at.random.pick({1, 1, 1, 0x41, 0x81, 0xc1}));
            at.set_byte(kBuffer + port + 0x26, at.random.pick({0, 0, 0xeb, 0xeb, 0x14, 0xff}));
        }
    };
    for (uint32_t i = 0; i < 0x68; i += 4) m.set_word(kRumble + i, random.next());
    m.set_word(kRumble + 4, 0x80112658u + 0x18 * random.below(3));
    m.set_word(kRumble + 8, random.chance(97) ? random.below(4) : 0xffffffffu);
    m.set_byte(0x8011c680u, random.next());
    return {kRumble};
}

int main(int argc, char** argv) {
    const Suite suite(argc, argv);
    int bad = suite.compare("func_8007F780", 1000, transfer, {}, kInteger);
    bad |= suite.compare("func_8007AB10", 1500, motor, {}, kInteger);
    bad |= suite.compare("func_8007AC78", 1500, motor, {}, kInteger);
    return bad;
}
