#include "librecomp/addresses.hpp"
#include <cstdint>

namespace lambo::wdc {

namespace {
uint8_t* memory = nullptr;
size_t capacity = 0;
}

// Called by the game initialization callback, before the runtime rebuilds
// its heap. The old allocation belongs to the previous heap generation.
void reset_scene_memory() {
    memory = nullptr;
    capacity = 0;
}

uint32_t reserve_scene_memory(uint8_t* rdram, size_t size) {
    if (size > capacity) {
        auto* next = static_cast<uint8_t*>(recomp::alloc(rdram, size));
        if (!next) return 0;
        if (memory) recomp::free(rdram, memory);
        memory = next;
        capacity = size;
    }
    return 0x80000000u + static_cast<uint32_t>(memory - rdram);
}

} // namespace lambo::wdc
