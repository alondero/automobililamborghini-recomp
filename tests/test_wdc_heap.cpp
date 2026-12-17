#ifdef NDEBUG
#undef NDEBUG
#endif
#include "lambo_wdc_scene_lists.h"
#include "librecomp/addresses.hpp"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <vector>

namespace {
std::vector<uint8_t> memory(0x400000);
size_t next_offset = 0x100000;
std::map<void*, size_t> live;
std::set<void*> freed;
int alloc_calls = 0;
int free_calls = 0;
bool fail_next = false;

void expect(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}
}

void* recomp::alloc(uint8_t* rdram, size_t size) {
    ++alloc_calls;
    if (fail_next) return nullptr;
    const size_t aligned = (size + 15u) & ~size_t(15u);
    void* ptr = rdram + next_offset;
    next_offset += aligned;
    expect(next_offset <= memory.size(), "test RDRAM arena exhausted");
    live[ptr] = aligned;
    return ptr;
}

void recomp::free(uint8_t*, void* ptr) {
    ++free_calls;
    expect(live.erase(ptr) == 1, "free of an untracked allocation");
    freed.insert(ptr);
}

int main() {
    using namespace lambo::wdc;
    uint8_t* rdram = memory.data();
    reset_scene_memory();
    const uint32_t first = reserve_scene_memory(rdram, 128);
    expect(first == 0x80000000u + 0x100000u, "first reservation uses the RDRAM allocator");
    expect(alloc_calls == 1 && free_calls == 0, "first reservation allocates once");
    expect(reserve_scene_memory(rdram, 64) == first && alloc_calls == 1 && free_calls == 0,
           "a smaller reservation keeps the existing capacity");
    expect(reserve_scene_memory(rdram, 128) == first && alloc_calls == 1 && free_calls == 0,
           "an equal reservation keeps the existing capacity");
    const uint32_t grown = reserve_scene_memory(rdram, 256);
    expect(grown == first + 128 && alloc_calls == 2 && free_calls == 1,
           "growth allocates a larger block and frees the old one");
    expect(freed.count(reinterpret_cast<void*>(memory.data() + 0x100000)) == 1,
           "growth freed the previous allocation");
    fail_next = true;
    expect(reserve_scene_memory(rdram, 512) == 0,
           "allocation failure reports no reservation");
    expect(alloc_calls == 3 && free_calls == 1, "failed allocation keeps the old block");
    expect(reserve_scene_memory(rdram, 128) == grown && alloc_calls == 3,
           "a smaller request still uses the surviving block after failure");
    fail_next = false;
    const uint32_t after_failure = reserve_scene_memory(rdram, 512);
    expect(after_failure == grown + 256 && alloc_calls == 4 && free_calls == 2,
           "later growth replaces the block after an earlier failure");
    reset_scene_memory();
    const uint32_t reset = reserve_scene_memory(rdram, 64);
    expect(alloc_calls == 5 && free_calls == 2,
           "reset drops the old generation without freeing it here");
    expect(reset != first && reset != grown && reset != after_failure,
           "reset forces a fresh allocation");
    return 0;
}
