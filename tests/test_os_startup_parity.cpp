// System start-up: guest/os/startup.c against the original ROM words.
#include "mips_parity.h"
using namespace mips;

namespace {
uint64_t pair(Machine& m, int i) { return static_cast<uint64_t>(m.arg(i)) << 32 | m.arg(i + 1); }
void result(Machine& m, uint64_t v) {
    m.result(static_cast<uint32_t>(v >> 32));
    m.r[3] = Machine::sign(static_cast<uint32_t>(v));
}
std::vector<uint32_t> start(Machine& m, Random& random, unsigned) {
    m.services[0x8007c660u] = [](Machine& at) { at.call("set status", 1); };
    m.services[0x8007c670u] = [](Machine& at) { at.call("status", 0); at.result(at.random.next()); };
    m.services[0x8007c680u] = [](Machine& at) { at.call("floating-point control", 1); at.result(at.random.next()); };
    m.services[0x8007c690u] = [](Machine& at) {
        at.call("read serial chip", 2);
        at.set_word(at.arg(1), at.random.next());
        at.result(at.random.chance(40) ? 0xffffffffu : 0);
    };
    m.services[0x8007c6e0u] = [](Machine& at) {
        at.call("write serial chip", 2);
        at.result(at.random.chance(40) ? 0xffffffffu : 0);
    };
    m.services[0x80074e60u] = [](Machine& at) { at.call("data cache", 2); };
    m.services[0x8007d040u] = [](Machine& at) { at.call("code cache", 2); };
    m.services[0x8007d0c0u] = [](Machine& at) { at.call("translation entry", 0); };
    m.services[0x8007d120u] = [](Machine& at) {
        at.call("read ROM", 2);
        at.log("before", {at.word(at.arg(1))});
        if (at.random.chance(90)) at.set_word(at.arg(1), at.random.chance(40) ? at.random.below(20) : at.random.next());
    };
    // The compiler's 64-bit multiply and divide; they touch nothing else.
    m.services[0x8007d2e8u] = [](Machine& at) { result(at, pair(at, 0) * pair(at, 2)); };
    m.services[0x8007d1e8u] = [](Machine& at) { result(at, pair(at, 0) / pair(at, 2)); };
    m.services[0x8007d440u] = [](Machine& at) { at.call("clear", 2); };
    for (uint32_t a = 0x80000000u; a < 0x80000400u; a += 4) m.set_word(a, random.next());
    m.set_word(0x80000300u, random.pick({0, 1, 2, 3, 0xffffffffu}));
    if (random.chance(50)) m.set_word(0x8000030cu, 0);
    if (random.chance(20)) { m.set_word(0x8008d080u, random.next()); m.set_word(0x8008d084u, random.next()); }
    return {};
}
}  // namespace

int main(int argc, char** argv) {
    const Suite suite(argc, argv);
    return suite.compare("__osInitialize_common", 4000, start);
}
