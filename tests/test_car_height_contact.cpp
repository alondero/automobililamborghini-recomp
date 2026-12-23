// Cars on a bridge must not touch the cars below it. The pair loop in
// guest/contact_search.c measures distance on the flat, so only its height check
// keeps two such cars apart.
#include "recomp.h"
#include "guest_patch_data.inc"
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <vector>

extern "C" void func_80060464(uint8_t*, recomp_context*);

static int box_tests = 0;

extern "C" {
// The exact test of two car outlines: say they overlap.
void func_80064980(uint8_t*, recomp_context* ctx) { ++box_tests; ctx->r2 = 1; }
// Only for a car with three contacts.
void func_8005F874(uint8_t*, recomp_context*) { std::abort(); }
}

static gpr at(uint32_t address) { return static_cast<int32_t>(address); }

static void floating(uint8_t* rdram, uint32_t address, float value) {
    int32_t bits;
    std::memcpy(&bits, &value, 4);
    MEM_W(0, at(address)) = bits;
}

static int contacts(float height) {
    constexpr uint32_t bodies = 0x800ce830u, stride = 0xe0u;
    std::vector<uint8_t> memory(0x900000);
    uint8_t* rdram = memory.data();
    // The compiled source reads its constants from the patch image.
    for (uint32_t i = 0; i < sizeof(guest_patch_data); ++i)
        MEM_BU(static_cast<int32_t>(i), at(0x80801000u)) = static_cast<uint8_t>(guest_patch_data[i]);
    MEM_H(0, at(0x800ce7ac)) = 2;
    for (uint32_t car = 0; car < 2; ++car) {
        floating(rdram, bodies + car * stride + 0x0c, 1000.0f + 50.0f * static_cast<float>(car));  // z
        floating(rdram, bodies + car * stride + 0x10, -400.0f);                                     // x
        floating(rdram, bodies + car * stride + 0x14, height * static_cast<float>(car));            // y, upwards
        floating(rdram, bodies + car * stride + 0xd0, 300.0f);                                      // radius
        MEM_W(0, at(bodies + car * stride + 0xc8)) = 2;                                             // a car
    }
    recomp_context ctx{};
    ctx.r29 = at(0x80700000);
    ctx.f_odd = &ctx.f0.u32h;
    box_tests = 0;
    func_80060464(rdram, &ctx);
    if (box_tests != MEM_W(0, at(0x800cf8d8))) std::abort();
    return box_tests;
}

int main() {
    int failures = 0;
    for (const auto& [height, expected] : {std::pair{0.0f, 1}, {99.0f, 1}, {-99.0f, 1}, {100.0f, 0}, {-100.0f, 0}, {800.0f, 0}}) {
        const int found = contacts(height);
        if (found == expected) continue;
        std::cerr << "cars " << height << " units apart in height: " << found << " contacts, expected " << expected << '\n';
        ++failures;
    }
    if (failures == 0) std::cout << "PASS cars at different heights do not touch\n";
    return failures != 0;
}
