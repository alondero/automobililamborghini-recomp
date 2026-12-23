// Message queues: guest/os/messages.c against the original ROM words.
#include "mips_parity.h"
using namespace mips;

namespace {
constexpr uint32_t kReady = 0x8008d1b8u, kAllThreads = 0x8008d1bcu, kRunning = 0x8008d1c0u, kNoThreads = 0x8008d1b0u;
constexpr uint32_t kThreads = 0x80300000u, kThreadStride = 0x200, kThreadCount = 8, kQueue = 0x80310000u;
uint32_t thread(uint32_t i) { return kThreads + i * kThreadStride; }

// guest/os/exceptions.s: highest priority first, behind equal ones.
void add(Machine& m, uint32_t list, uint32_t added) {
    const int priority = static_cast<int>(m.word(added + 4));
    uint32_t link = list;
    while (static_cast<int>(m.word(m.word(link) + 4)) >= priority) link = m.word(link);
    m.set_word(added, m.word(link));
    m.set_word(link, added);
    m.set_word(added + 8, list);
}
uint32_t take(Machine& m, uint32_t list) {
    const uint32_t first = m.word(list);
    m.set_word(list, m.word(first));
    return first;
}
void interrupts(Machine& m) {
    m.services[0x8007d4e0u] = [](Machine& at) { at.call("interrupts off", 0); at.result(at.random.below(2)); };
    m.services[0x8007d500u] = [](Machine& at) { at.call("interrupts back", 1); };
}
void lists(Machine& m) {
    m.services[0x8007ce5cu] = [](Machine& at) { at.call("add thread", 2); add(at, at.arg(0), at.arg(1)); };
    m.services[0x8007cea4u] = [](Machine& at) { at.call("take thread", 1); at.result(take(at, at.arg(0))); };
}

constexpr uint32_t kMessages = 0x80311000u;

// While a thread waits, others send and receive. The queue may or may not be
// usable when it runs again, but in the end it is.
void others_ran(Machine& m) {
    m.call("give up processor", 1);
    const uint32_t queue = m.arg(0) & ~4u;
    const int capacity = static_cast<int>(m.word(queue + 0x10));
    m.set_word(kRunning, thread(m.random.below(kThreadCount)));
    m.set_word(queue + 0xc, m.random.below(static_cast<unsigned>(capacity)));
    const bool receiving = m.arg(0) == queue;
    const int count = m.random.chance(60) ? m.random.between(1, capacity - 1) : receiving ? 0 : capacity;
    m.set_word(queue + 8, static_cast<uint32_t>(count));
    m.set_word(queue + (m.random.below(2) ? 4 : 0), m.random.below(2) ? kNoThreads : thread(0));
}
std::vector<uint32_t> queue(Machine& m, Random& random) {
    interrupts(m);
    lists(m);
    m.services[0x80073390u] = [](Machine& at) { at.call("start thread", 1); };
    m.services[0x8007cd5cu] = others_ran;
    for (uint32_t i = 0; i < kThreadCount; ++i) {
        m.set_word(thread(i), kNoThreads);
        m.set_word(thread(i) + 4, random.pick({0, 1, 10, 10, 50, 127}));
        m.set_half(thread(i) + 0x10, 4);
    }
    m.set_word(kRunning, thread(7));
    const int capacity = random.between(2, 9);
    m.set_word(kQueue, kNoThreads);
    m.set_word(kQueue + 4, kNoThreads);
    for (uint32_t i = 0; i < random.below(4); ++i) add(m, kQueue + 4 * random.below(2), thread(i));
    m.set_word(kQueue + 8, static_cast<uint32_t>(random.pick({0, static_cast<uint32_t>(capacity), static_cast<uint32_t>(random.between(0, capacity))})));
    m.set_word(kQueue + 0xc, random.below(static_cast<unsigned>(capacity)));
    m.set_word(kQueue + 0x10, static_cast<uint32_t>(capacity));
    m.set_word(kQueue + 0x14, kMessages);
    if (random.chance(3)) {         // no real queue, but the compiler checks for this divisor
        m.set_word(kQueue + 8, 0xfffffffbu);
        m.set_word(kQueue + 0x10, 0xffffffffu);
    }
    for (uint32_t i = 0; i < 12; ++i) m.set_word(kMessages + 4 * i, random.next());
    return {kQueue};
}
std::vector<uint32_t> create(Machine& m, Random& random, unsigned) {
    for (uint32_t o = 0; o < 0x20; o += 4) m.set_word(kQueue + o, random.next());
    return {kQueue, random.next(), random.next()};
}
std::vector<uint32_t> set_event(Machine& m, Random& random, unsigned) {
    interrupts(m);
    for (uint32_t o = 0; o < 0x80; o += 4) m.set_word(0x8011c5b0u + o, random.next());
    return {random.below(16), random.next(), random.next()};
}
std::vector<uint32_t> receive(Machine& m, Random& random, unsigned) {
    queue(m, random);
    return {kQueue, random.chance(30) ? 0 : 0x80312000u, random.pick({0, 1, 1, 2, 0xffffffffu})};
}
std::vector<uint32_t> send(Machine& m, Random& random, unsigned) {
    queue(m, random);
    return {kQueue, random.next(), random.pick({0, 1, 1, 2, 0xffffffffu})};
}
}  // namespace

int main(int argc, char** argv) {
    const Suite suite(argc, argv);
    int failed = 0;
    failed |= suite.compare("osCreateMesgQueue", 200, create);
    failed |= suite.compare("osSetEventMesg", 500, set_event);
    // A capacity of 0 traps, and so does the lowest integer divided by -1.
    failed |= suite.compare("osRecvMesg", 4000, receive, {0x80074510u, 0x80074528u}, kInteger);
    failed |= suite.compare("osSendMesg", 4000, send, {0x80074fb0u, 0x80074fc8u}, kInteger);
    return failed;
}
