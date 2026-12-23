// Threads: guest/os/threads.c against the original ROM words.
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

// Eight threads: some ready, some in the two lists of a queue, some stopped.
// Priorities repeat, so the order of equal ones matters.
void threads(Machine& m, Random& random) {
    interrupts(m);
    lists(m);
    m.services[0x8007cd5cu] = [](Machine& at) {     // another thread runs, then this one again
        at.call("give up processor", 1);
        if (at.random.chance(50)) at.set_word(kRunning, thread(at.random.below(kThreadCount)));
    };
    m.services[0x8007ceb4u] = [](Machine& at) { at.call("run ready thread", 0); };
    for (uint32_t list : {kReady, kQueue, kQueue + 4}) m.set_word(list, kNoThreads);
    uint32_t next = random.chance(50) ? 0 : kNoThreads;
    for (uint32_t i = 0; i < kThreadCount; ++i) {
        const uint32_t at = thread(i);
        for (uint32_t o = 0; o < 0x1b0; o += 4) m.set_word(at + o, random.next());
        m.set_word(at, 0);
        m.set_word(at + 4, random.pick({0, 1, 10, 10, 50, 127}));
        m.set_word(at + 8, 0);
        m.set_word(at + 0xc, next);
        next = at;
        const unsigned place = random.below(5);
        m.set_half(at + 0x10, place == 0 ? 2 : place < 3 ? 8 : place == 3 ? 1 : 4);
        if (place == 0) add(m, kReady, at);
        else if (place < 3) add(m, kQueue + 4 * (place - 1), at);
        else if (place == 3 && random.chance(60)) m.set_word(at + 8, random.pick({kReady, kQueue}));
    }
    m.set_word(kAllThreads, next);
    m.set_word(kRunning, thread(random.below(kThreadCount)));
}
std::vector<uint32_t> create(Machine& m, Random& random, unsigned) {
    threads(m, random);
    return {0x80320000u, random.next(), 0x80000000u | random.next() >> 8, random.next(),
            random.chance(80) ? 0x80000000u | (random.next() >> 8 & ~7u) : random.next(), random.next()};
}
std::vector<uint32_t> start(Machine& m, Random& random, unsigned) {
    threads(m, random);
    const uint32_t started = thread(random.below(kThreadCount));
    if (random.chance(20)) m.set_word(kRunning, 0);
    if (random.chance(5)) m.set_half(started + 0x10, random.next());
    return {started};
}
std::vector<uint32_t> set_priority(Machine& m, Random& random, unsigned) {
    threads(m, random);
    const uint32_t changed = random.chance(20) ? 0 : thread(random.below(kThreadCount));
    if (changed && !m.word(changed + 8)) m.set_word(changed + 8, kQueue);
    return {changed, random.pick({0, 1, 10, 49, 50, 128, 0x7fffffffu})};
}
std::vector<uint32_t> get_priority(Machine& m, Random& random, unsigned) {
    threads(m, random);
    return {random.chance(30) ? 0 : thread(random.below(kThreadCount))};
}
std::vector<uint32_t> unlink_one(Machine& m, Random& random, unsigned) {
    threads(m, random);
    // The end record is an empty list: its next thread is 0.
    return {random.pick({kReady, kQueue, kQueue + 4, kNoThreads}), thread(random.below(kThreadCount))};
}
std::vector<uint32_t> destroy(Machine& m, Random& random, unsigned) {
    threads(m, random);
    uint32_t ended = random.chance(30) ? 0 : thread(random.below(kThreadCount));
    if (ended && !m.word(ended + 8)) m.set_word(ended + 8, kQueue);
    if (random.chance(20)) {
        // Not in the list of all threads. Only a list that ends in 0 lets the search end.
        m.set_word(thread(0) + 0xc, 0);
        ended = 0x80320000u;
        for (uint32_t o = 0; o < 0x1b0; o += 4) m.set_word(ended + o, random.next());
        m.set_word(ended + 8, kQueue);
        if (random.chance(50)) m.set_half(ended + 0x10, 1);
        if (random.chance(20)) m.set_word(kAllThreads, thread(0));
    }
    return {ended};
}
}  // namespace

int main(int argc, char** argv) {
    const Suite suite(argc, argv);
    int failed = 0;
    failed |= suite.compare("osCreateThread", 500, create);
    failed |= suite.compare("osStartThread", 4000, start);
    failed |= suite.compare("osSetThreadPri", 4000, set_priority);
    failed |= suite.compare("osGetThreadPri", 500, get_priority, {}, kInteger);
    failed |= suite.compare("func_8007E260", 2000, unlink_one);
    failed |= suite.compare("func_80085B10", 4000, destroy);
    return failed;
}
