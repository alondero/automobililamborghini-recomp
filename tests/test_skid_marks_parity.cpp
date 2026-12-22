// USA skid mark parity against its generated ROM oracle.
#include "emitter_stubs.h"
using namespace parity;

PARITY_BODY(func_800152BC);
PARITY_BODY(func_800165FC);

constexpr uint32_t kMarks = 0x800bb080u, kNewest = 0x800bf080u, kState = 0x800bf0c0u;
constexpr uint32_t kPoints = 0x800bf0e0u, kTriangleOf = 0x800bf1a0u, kTriangles = 0x80400000u;

extern "C" {
void func_80015E90(uint8_t* rdram, recomp_context*) { record("next piece", rdram, {}); }
void func_800161AC(uint8_t* rdram, recomp_context*) { record("start piece", rdram, {}); }
void func_80075720(uint8_t* rdram, recomp_context* ctx) { math("square root", rdram, ctx, std::sqrt); }
}

static std::vector<uint32_t> field(uint8_t* rdram, Random& random, unsigned) {
    pattern_tables(rdram);
    word(rdram, 0x800bf1c4, kTriangles);
    for (uint32_t i = 0; i < 64; ++i) half(rdram, kTriangles + i * 16 + 14, random.chance(20) ? random.pick({1, 3, -1}) : 0);
    for (uint32_t player = 0; player < 4; ++player) {
        const uint32_t car = random.below(kVehicleCount);
        half(rdram, 0x80901102 + player * 2, static_cast<int>(car));
        const float speed = random.pick({0, 1, 40}) * 1.0f, heading = random.range(-3.1f, 3.1f);
        floating(rdram, vehicle(car) + 0x6c, random.range(-speed, speed));
        floating(rdram, vehicle(car) + 0x74, random.range(-speed, speed));
        floating(rdram, vehicle(car) + 0x40, std::sin(heading));
        floating(rdram, vehicle(car) + 0x44, std::cos(heading));
    }
    for (uint32_t trail = 0; trail < 16; ++trail) {
        const uint32_t newest = random.below(16), mark = kMarks + trail * 0x400 + newest * 0x40;
        half(rdram, kNewest + trail * 2, static_cast<int>(newest));
        half(rdram, kState + trail * 2, random.pick({0, 1, 2, 2, 2, 3, 5, 6, 7}));
        half(rdram, kTriangleOf + trail * 2, static_cast<int>(random.below(64)));
        float point[3];
        for (uint32_t axis = 0; axis < 3; ++axis) {
            point[axis] = random.range(-9000.0f, 9000.0f);
            floating(rdram, kPoints + trail * 12 + axis * 4, point[axis]);
        }
        const float bend = random.range(-3.1f, 3.1f), length = random.pick({40, 74, 100, 200, 299, 400}) * 1.0f;
        for (uint32_t offset = 0; offset < 0x40; offset += 4) floating(rdram, mark + offset, random.range(-9000.0f, 9000.0f));
        const float along = random.chance(60) ? bend + random.range(-0.4f, 0.4f) : random.range(-3.1f, 3.1f);
        floating(rdram, mark + 0x08, std::sin(along));
        floating(rdram, mark + 0x0c, std::cos(along));
        for (uint32_t edge = 0; edge < 2; ++edge) {
            const float side = edge ? 16.0f : -16.0f;
            floating(rdram, mark + 0x10 + edge * 12, point[0] - length * std::sin(bend) + side * std::cos(bend));
            floating(rdram, mark + 0x18 + edge * 12, point[2] - length * std::cos(bend) - side * std::sin(bend));
        }
    }
    return {};
}

static std::vector<uint32_t> view(uint8_t* rdram, Random& random, unsigned) {
    pattern_tables(rdram);
    const uint32_t channel = random.between(1, 4), port = random.between(1, 4);
    half(rdram, 0x800ce6aa, static_cast<int>(channel));
    half(rdram, 0x800ce6a6, static_cast<int>(port));
    half(rdram, 0x80900100 + port * 2, random.pick({0, 300, 900, 40000}));
    const float turn = random.range(-3.1f, 3.1f);
    const float eye_x = random.range(-9000.0f, 9000.0f), eye_z = random.range(-9000.0f, 9000.0f);
    floating(rdram, 0x80900d00 + channel * 4, std::sin(turn));
    floating(rdram, 0x80900c00 + channel * 4, std::cos(turn));
    floating(rdram, 0x80900600 + channel * 4, eye_x);
    floating(rdram, 0x80900800 + channel * 4, eye_z);
    word(rdram, 0x800a39cc, 0x80400000u);
    half(rdram, 0x800986b8, random.between(0, 40));
    half(rdram, 0x8008c184, random.between(0, 1));
    half(rdram, 0x800bb078, random.chance(15) ? random.between(990, 1023) : random.between(0, 100) * 4);
    for (uint32_t trail = 0; trail < 16; ++trail) {
        // A short trail in shuffled places of the ring.
        std::array<uint32_t, 16> order;
        for (uint32_t i = 0; i < 16; ++i) order[i] = i;
        for (uint32_t i = 0; i < 15; ++i) std::swap(order[i], order[i + random.below(16 - i)]);
        const uint32_t length = random.below(6);
        half(rdram, kNewest + trail * 2, length ? static_cast<int>(order[0]) : -1);
        for (uint32_t i = 0; i < length; ++i) {
            const uint32_t mark = kMarks + trail * 0x400 + order[i] * 0x40;
            half(rdram, mark + 2, i + 1 < length ? static_cast<int>(order[i + 1]) : -1);
            const float away = random.range(-3000.0f, 9000.0f), side = random.range(-3000.0f, 3000.0f);
            const float x = eye_x + away * std::sin(turn) + side * std::cos(turn);
            const float z = eye_z + away * std::cos(turn) - side * std::sin(turn);
            for (uint32_t corner = 0; corner < 4; ++corner) {
                floating(rdram, mark + 0x10 + corner * 12, x + random.range(-200.0f, 200.0f));
                floating(rdram, mark + 0x14 + corner * 12, random.range(-500.0f, 500.0f));
                floating(rdram, mark + 0x18 + corner * 12, z + random.range(-200.0f, 200.0f));
            }
        }
    }
    return {};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_800165FC, base, 4000, view, {
        // -1, tested again after every negative number has left.
        0x80015c55}) |
        COMPARE_BODY(func_800152BC, base, 4000, field, {
        // A trail state other than 0 to 3, after the mask.
        0x80014a18});
}
