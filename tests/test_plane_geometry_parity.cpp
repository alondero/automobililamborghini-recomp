// USA ground-plane geometry parity against its generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_80014AC0);
PARITY_BODY(func_80037F5C);

constexpr uint32_t kVertices = 0x80308000u, kVertexCount = 200;

static std::vector<uint32_t> edge(uint8_t* rdram, Random& random, unsigned) {
    // Negative indices read in front of the table, as the original would.
    word(rdram, 0x800bf1c0, kVertices);
    const int reach = random.pick({3, 40, 2000, 32767});
    for (int i = -4; i < static_cast<int>(kVertexCount); ++i)
        for (uint32_t axis = 0; axis < 8; ++axis)
            half(rdram, kVertices + static_cast<uint32_t>(i * 16) + axis * 2, random.between(-reach, reach));
    uint32_t corner[3];
    for (uint32_t& c : corner) c = static_cast<uint32_t>(random.between(random.chance(5) ? -4 : 0, kVertexCount - 1));
    if (random.chance(5)) corner[2] = corner[random.below(2)];
    float x = random.range(-1.2f, 1.2f) * static_cast<float>(reach), z = random.range(-1.2f, 1.2f) * static_cast<float>(reach);
    if (random.chance(20)) {    // exactly on the edge's line, or on a corner
        const uint32_t at = kVertices + corner[random.below(3)] * 16;
        x = static_cast<float>(get_half(rdram, at));
        z = static_cast<float>(get_half(rdram, at + 4));
    }
    floating(rdram, 0x8009884c, x);
    floating(rdram, 0x800988d8, z);
    // Only the low half of each argument counts.
    for (uint32_t& c : corner) if (random.chance(20)) c = (c & 0xffffu) | (random.next() & 0xffff0000u);
    return {corner[0], corner[1], corner[2]};
}

static std::vector<uint32_t> direction(uint8_t* rdram, Random& random, unsigned index) {
    static const float special[] = {0.0f, -0.0f, 1.0f, -1.0f, 0.70710678f, -0.70710678f, 0.92387950f, 1e-30f, 300.0f};
    float x, y;
    if (index < 81) {
        x = special[index / 9];
        y = special[index % 9];
    } else {
        const float turn = random.range(0.0f, 6.2831853f);
        const float length = random.chance(75) ? 1.0f : random.range(0.0f, 1.5f);
        x = std::cos(turn) * length;
        y = std::sin(turn) * length;
    }
    float_arguments = {x, y};
    for (const uint32_t at : {0x800ce788u, 0x800ce7c0u, 0x800ce7c8u}) word(rdram, at, random.next());
    return {};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80014AC0, base, 6000, edge, {}, 1, kInteger) |
           COMPARE_BODY(func_80037F5C, base, 20000, direction, {}, 1, kFloat);
}
