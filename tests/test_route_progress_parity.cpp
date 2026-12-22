// USA waypoint progress parity against its generated ROM oracle.
#include "race_core_parity.h"
using namespace parity;

extern "C" void func_80028250(uint8_t*, recomp_context*);
extern "C" void func_80028250_reference(uint8_t*, recomp_context*);

extern "C" void func_80066F84(uint8_t* rdram, recomp_context* ctx) { sound(rdram, ctx); }
extern "C" void func_80075720(uint8_t* rdram, recomp_context* ctx) {
    math("square root", rdram, ctx, [](float v) { return std::sqrt(v); });
}
// Track events may move the racer's lap and route, as the pit events do.
extern "C" void func_8002AE94(uint8_t* rdram, recomp_context* ctx) {
    record("track event", rdram, {low(ctx->r4), low(ctx->r5)});
    const uint32_t r = racer(static_cast<uint32_t>(get_half(rdram, 0x800ce6aa)));
    if (reply(4) == 0) half(rdram, r + 0x0a, get_half(rdram, r + 0x0a) + 1);
    if (reply(5) == 0) {
        const uint32_t route = reply(6);
        half(rdram, r + 0x0c, static_cast<int>(route));
        half(rdram, 0x800ce68c, get_half(rdram, 0x80121752u + route * 0x10));
        half(rdram, 0x800ce688, get_half(rdram, 0x80121750u + route * 0x10));
    }
}

constexpr uint32_t kWaypoints = 0x80260000u, kRoutes = 0x80121750u;

static std::vector<uint32_t> configure(uint8_t* rdram, Random& random, unsigned index) {
    pattern_tables(rdram);
    const unsigned channel = random.chance(70) ? 1 + random.below(4) : 5 + random.below(12);
    const uint32_t car = (channel * 5 + index) % 64;
    const uint32_t v = vehicle(car), r = racer(channel);
    half(rdram, 0x80098398, static_cast<int>(car));
    half(rdram, 0x800ce6aa, static_cast<int>(channel));
    half(rdram, 0x800ce6a4, random.between(1, 4));
    half(rdram, 0x800ce6b4, random.between(0, 4));
    half(rdram, 0x800ce7a8, random.chance(50));
    for (uint32_t i = 0; i < 17; ++i) {
        half(rdram, 0x800987e8u + i * 2, random.chance(12));
        half(rdram, 0x800986b0u + i * 2, random.chance(12) ? 7 : 0);
        half(rdram, 0x800986c0u + i * 2, 9);
    }
    // Six routes of consecutive waypoints. Lengths fall on both sides of the
    // 30-waypoint pit search.
    int first[6], last[6], next = 0;
    for (int i = 0; i < 6; ++i) {
        first[i] = next;
        last[i] = next + random.pick({0, 3, 12, 28, 29, 30, 31, 45, 70});
        next = last[i] + 1;
        const uint32_t route = kRoutes + static_cast<uint32_t>(i) * 0x10;
        half(rdram, route, first[i]);
        half(rdram, route + 2, last[i]);
        half(rdram, route + 4, (i + 5) % 6);
        half(rdram, route + 6, (i + 1) % 6);
        half(rdram, route + 8, random.chance(30) ? -1 : (i + 2) % 6);
        half(rdram, route + 10, random.chance(30) ? -1 : (i + 4) % 6);
        half(rdram, route + 12, i * 15);
        half(rdram, route + 14, random.between(5, 40));
    }
    word(rdram, 0x800bf1c8, kWaypoints);
    const float turn = random.range(-0.12f, 0.12f), stride = random.range(2.0f, 9.0f);
    float x = random.range(-300, 300), z = random.range(-300, 300), heading = random.range(-3.1f, 3.1f);
    for (int i = 0; i < next; ++i) {
        const uint32_t point = kWaypoints + static_cast<uint32_t>(i) * 0x10;
        floating(rdram, point, x);
        floating(rdram, point + 4, z);
        half(rdram, point + 8, random.between(4, 24));
        half(rdram, point + 10, random.pick({0, 0, 0, 1, 1, 3, 4, 5, 18, 26}));
        x += stride * std::cos(heading);
        z += stride * std::sin(heading);
        heading += turn;
    }
    const int route = random.between(0, 5);
    const int from = random.pick({first[route], last[route], std::min(first[route] + 1, last[route]), std::max(last[route] - 1, first[route]),
                                  random.between(first[route], last[route])});
    half(rdram, r + 0x0c, route);
    half(rdram, r + 0x0e, from);
    half(rdram, r + 0x10, random.chance(60) ? from : from + 1);
    half(rdram, r + 0x0a, random.between(0, 2));
    half(rdram, r + 0x28, random.chance(50));
    half(rdram, r + 0x82, random.pick({0, 0, 1, 20, -1}));
    half(rdram, v + 0x0e, static_cast<int>(channel));
    // Near the waypoint, beside it, or on another route's road.
    const bool elsewhere = random.chance(45);
    const int other = random.pick({(route + 2) % 6, (route + 4) % 6});
    const int near = !elsewhere ? from : random.chance(50) ? std::min(first[other] + random.between(0, 34), last[other])
                                                           : std::max(last[other] - random.between(0, 34), first[other]);
    const uint32_t point = kWaypoints + static_cast<uint32_t>(near) * 0x10;
    const float reach = elsewhere ? 5.0f : random.chance(30) ? 30.0f : stride * 1.6f;
    floating(rdram, v + 0x14, (get_float(rdram, point) + random.range(-reach, reach)) * 100.0f);
    floating(rdram, v + 0x1c, (get_float(rdram, point + 4) + random.range(-reach, reach)) * 100.0f);
    return {};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return compare("route progress", func_80028250, func_80028250_reference, base, 12000, configure,
                   // Second tests of the direction flag inside a branch that already chose it.
                   {0x80027bc8u, 0x8002816cu});
}
