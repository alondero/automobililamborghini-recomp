// Complete USA race/AI control parity against the independently generated ROM
// oracle. Service stubs record ordered calls and their arguments; this is not a
// physics or presentation test.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <vector>

#include "recomp.h"
#include "guest_patch_data.inc"

extern "C" void func_8002D37C(uint8_t*, recomp_context*);
extern "C" void func_8002D37C_reference(uint8_t*, recomp_context*);
extern "C" unsigned race_reference_cap(uint8_t*);

static std::vector<std::array<uint32_t, 16>> calls;
static unsigned cap_value = 100;
static unsigned guest_cap_queries = 0;
static unsigned reference_cap_queries = 0;
static unsigned last_case_queries = 0;

extern "C" unsigned race_reference_cap(uint8_t*) {
    ++reference_cap_queries;
    std::array<uint32_t, 16> e{};
    e[0] = 8;
    calls.push_back(e);
    return cap_value;
}

extern "C" void lambo_ai_maneuver_cap_query(uint8_t*, recomp_context* ctx) {
    ++guest_cap_queries;
    std::array<uint32_t, 16> e{};
    e[0] = 8;
    calls.push_back(e);
    ctx->r2 = static_cast<gpr>(static_cast<int32_t>(cap_value));
}

// The game's own weather: the values of its tables.
extern "C" void lambo_ai_turn_speed(uint8_t*, recomp_context* ctx) { ctx->f0.fl = ctx->f12.fl; }
extern "C" void lambo_ai_mistake_ticks(uint8_t*, recomp_context* ctx) { ctx->r2 = ctx->r4; }

static gpr address(uint32_t a) { return static_cast<gpr>(static_cast<int32_t>(a)); }
static void half(uint8_t* rdram, uint32_t a, int v) { MEM_H(0, address(a)) = v; }
static void word(uint8_t* rdram, uint32_t a, uint32_t v) { MEM_W(0, address(a)) = v; }
static void byte(uint8_t* rdram, uint32_t a, int v) { MEM_B(0, address(a)) = v; }
static void floating(uint8_t* rdram, uint32_t a, float v) {
    uint32_t bits;
    std::memcpy(&bits, &v, 4);
    word(rdram, a, bits);
}
static void record(int id, uint8_t* rdram, recomp_context* ctx) {
    if (calls.size() > 100000) {
        std::cerr << "a computer driver never finishes its update\n";
        std::_Exit(1);
    }
    std::array<uint32_t, 16> e{};
    e[0] = static_cast<uint32_t>(id);
    if (id == 3) {
        e[1] = ctx->f12.u32l;
        e[2] = ctx->f14.u32l;
    } else if (id == 4) {
        e[1] = static_cast<uint32_t>(ctx->r4);
        e[2] = static_cast<uint32_t>(ctx->r5);
        e[3] = static_cast<uint32_t>(ctx->r6);
        e[4] = static_cast<uint32_t>(ctx->r7);
        e[5] = static_cast<uint32_t>(MEM_W(0x10, ctx->r29));
    } else if (id == 5 || id == 6 || id == 7) {
        e[1] = ctx->f12.u32l;
    }
    calls.push_back(e);
}

extern "C" void func_80029DCC(uint8_t* rdram, recomp_context* ctx) { record(1, rdram, ctx); }
extern "C" void func_8002A070(uint8_t* rdram, recomp_context* ctx) { record(2, rdram, ctx); }
extern "C" void func_80037F5C(uint8_t* rdram, recomp_context* ctx) {
    record(3, rdram, ctx);
    ctx->f0.fl = std::atan2(ctx->f12.fl, ctx->f14.fl);
}
extern "C" void func_80066F84(uint8_t* rdram, recomp_context* ctx) { record(4, rdram, ctx); }
extern "C" void func_80075720(uint8_t* rdram, recomp_context* ctx) {
    record(5, rdram, ctx);
    ctx->f0.fl = std::sqrt(ctx->f12.fl);
}
extern "C" void func_80075730(uint8_t* rdram, recomp_context* ctx) {
    record(6, rdram, ctx);
    ctx->f0.fl = std::sin(ctx->f12.fl);
}
extern "C" void func_800758F0(uint8_t* rdram, recomp_context* ctx) {
    record(7, rdram, ctx);
    ctx->f0.fl = std::cos(ctx->f12.fl);
}
extern "C" void switch_error(const char* name, uint32_t a, uint32_t v) {
    std::cerr << name << " invalid switch " << std::hex << a << ' ' << v << '\n';
    std::abort();
}
extern "C" recomp_func_t* get_function(int32_t vram) {
    std::cerr << "Unexpected get_function " << std::hex << static_cast<uint32_t>(vram) << '\n';
    std::abort();
}

static const int kWidths[] = {10, 20, 40, 80, 160, 320};
static const int kEvents[] = {0, 1, 5, 6, 15, 16, 20, 26, 27};
static const int kThrottles[] = {-32768, -20, 0, 49, 90, 99, 100, 32757, 32767};
static void point_xy(unsigned index, float& x, float& z) {
    x = static_cast<float>(static_cast<int>((index * 37) % 500) - 200);
    z = static_cast<float>(static_cast<int>((index * 53) % 700) - 300);
}

static std::vector<uint8_t> make_base(const std::vector<uint8_t>& rom) {
    std::vector<uint8_t> memory(0x924000, 0);
    auto* rdram = memory.data();
    // Linear main-image data supplies the read-only float/double constants and
    // tuning tables at 0x8008xxxx..0x8008ffff. The oracle and guest read the
    // same ROM-backed tables as the retail program.
    for (size_t off = 0x80c00; off < 0x90c00; ++off)
        byte(rdram, 0x80080000u + static_cast<uint32_t>(off - 0x80c00), rom[off]);
    for (size_t i = 0; i < sizeof(guest_patch_data); ++i)
        byte(rdram, 0x80801000u + static_cast<uint32_t>(i), guest_patch_data[i]);

    word(rdram, 0x800bf1c8, 0x80100000u);
    for (unsigned i = 0; i < 128; ++i) {
        const uint32_t a = 0x80100000u + i * 0x10u;
        float x, z;
        point_xy(i, x, z);
        floating(rdram, a, x);
        floating(rdram, a + 4, z);
        half(rdram, a + 8, kWidths[i % 6]);
        half(rdram, a + 10, kEvents[i % 9]);
    }
    // Checkpoint records are written by the body before being read; leave the
    // five records zero so any missed initialization is visible.
    return memory;
}

struct Params {
    unsigned cap;
    unsigned field_size;
    unsigned channel;
    unsigned difficulty;
    unsigned direction;
    unsigned players;
    unsigned mode;
    unsigned variant;
    unsigned fixture;
    bool focused_cap;
    unsigned throttle_case;
};

static void set_ranges(uint8_t* rdram, bool linked) {
    for (unsigned r = 0; r < 16; ++r) {
        const uint32_t a = 0x80121750u + r * 0x10u;
        const bool odd = (r & 1u) != 0;
        half(rdram, a + 0, odd ? 16 : 0);
        half(rdram, a + 2, odd ? 31 : 15);
        half(rdram, a + 4, odd ? 0 : 1);
        half(rdram, a + 6, odd ? 0 : 1);
        half(rdram, a + 8, linked ? 2 : -1);
        half(rdram, a + 10, linked ? 3 : -1);
        half(rdram, a + 12, 0);
        half(rdram, a + 14, 0);
    }
}

static void configure_case(std::vector<uint8_t>& initial, const Params& p) {
    auto* rdram = initial.data();
    half(rdram, 0x800ce7ac, p.field_size);
    half(rdram, 0x800ce6a4, p.players);
    half(rdram, 0x800ce6b4, p.mode);
    half(rdram, 0x800ce79c, p.difficulty);
    half(rdram, 0x800ce794, p.fixture % 6);
    half(rdram, 0x800ce7a8, p.direction);
    half(rdram, 0x800ce6aa, p.channel);

    const bool linked = p.variant < 2;
    set_ranges(rdram, linked);

    const bool narrow = (p.variant & 1u) == 0; // variants 0/2 place the active racer at the point
    const unsigned active_range = (p.fixture + p.variant) % 2;
    const unsigned range_base = active_range ? 16 : 0;
    const unsigned range_last = active_range ? 31 : 15;
    unsigned active_waypoint;
    if (p.focused_cap) {
        active_waypoint = range_base + 5;
    } else if (p.variant == 0) {
        active_waypoint = range_last;
    } else if (p.variant == 1) {
        active_waypoint = range_base;
    } else if (p.variant == 2) {
        active_waypoint = range_base + 7;
    } else {
        active_waypoint = range_base + 1;
    }

    const unsigned shift = (p.fixture + p.variant) % 17;
    for (unsigned c = 0; c < 17; ++c) {
        const unsigned v = (c + shift) % 17;
        half(rdram, 0x80901100u + c * 2u, static_cast<int>(v));
    }
    const unsigned active_vehicle = (p.channel + shift) % 17;
    half(rdram, 0x80098398, static_cast<int>(active_vehicle));

    for (unsigned c = 0; c < 17; ++c) {
        const uint32_t ra = 0x80902000u + c * 0x84u;
        const bool active = c == p.channel;
        unsigned wp = active ? active_waypoint : range_base + ((c * 5 + p.variant * 3) % 16);
        if (!active && p.variant < 2) {
            // Nearby competitors exercise the shared-waypoint and proximity
            // comparisons without changing the active channel.
            const unsigned neighbours[] = {0, 1, 16, 255, 254};
            const unsigned n = neighbours[(c + p.variant) % 5];
            if (n == 0) wp = active_waypoint;
            else if (n == 1) wp = active_waypoint + 1;
            else if (n == 16) wp = active_waypoint >= 2 ? active_waypoint - 1 : active_waypoint + 2;
            else if (n == 255) wp = active_waypoint + 2;
            else wp = active_waypoint >= 4 ? active_waypoint - 2 : active_waypoint + 3;
        }
        half(rdram, ra + 0x0c, active_range);
        half(rdram, ra + 0x0e, static_cast<int>(wp % 32));
        half(rdram, ra + 0x02, active ? (p.variant == 0 ? 0 : p.variant == 1 ? 3 : p.variant == 2 ? 1 : ((p.fixture & 1u) ? 2 : 0))
                                       : static_cast<int>((c + p.variant) % 4));
        half(rdram, ra + 0x04, active ? static_cast<int>(p.variant * 3) : static_cast<int>((c + p.fixture) % 8));
        floating(rdram, ra + 0x14, active ? (p.focused_cap ? 0.0f : 12.0f + static_cast<float>(p.fixture % 41))
                                           : static_cast<float>((c * 7) % 31) + 2.0f);
        floating(rdram, ra + 0x18, active ? (p.focused_cap ? 0.0f : static_cast<float>((p.variant == 2 ? 40 : 8) + (p.fixture % 17)))
                                           : 5.0f + static_cast<float>((c + p.variant) % 11));
        half(rdram, ra + 0x2e, active ? (p.focused_cap ? 1000 : (p.variant == 0 ? -5 : p.variant == 1 ? 0 : p.variant == 2 ? 5 : 100))
                                      : static_cast<int>((c % 5) * 3 - 2));
        half(rdram, ra + 0x30, active ? (p.focused_cap ? 0 : (p.variant == 0 ? 0 : p.variant == 1 ? 1 : p.variant == 2 ? 40 : 0))
                                      : static_cast<int>((c + p.variant) % 3 == 0 ? 1 : 0));
        half(rdram, ra + 0x32, active && p.variant == 2 ? 0x258 : static_cast<int>((c * 23) % 511));
        half(rdram, ra + 0x34, active && p.variant == 3 ? 15 : static_cast<int>((c + p.fixture) % 16));
        half(rdram, ra + 0x44, active ? static_cast<int>(p.variant == 0 ? 0 : p.variant == 1 ? 60 : p.variant == 2 ? 100 : 32767)
                                      : static_cast<int>((c * 13) % 101));
        half(rdram, ra + 0x50, active ? static_cast<int>(p.variant & 1u) : static_cast<int>((c + p.variant) & 1u));
        half(rdram, ra + 0x80, active ? static_cast<int>(p.variant == 0 ? 0 : p.variant == 1 ? 5 : p.variant == 2 ? 200 : 1)
                                      : static_cast<int>((c * 9 + p.variant * 7) % 201));
    }

    for (unsigned c = 0; c < 17; ++c) {
        const uint32_t va = 0x80910000u + c * 0x10cu;
        half(rdram, va + 0x0e, 0);
    }
    for (unsigned c = 0; c < 17; ++c) {
        const uint32_t v = (c + shift) % 17;
        const uint32_t va = 0x80910000u + v * 0x10cu;
        const bool active = c == p.channel;
        const unsigned racer_wp = active ? active_waypoint : (range_base + ((c * 5 + p.variant * 3) % 16));
        float px, pz;
        point_xy(racer_wp % 32, px, pz);
        float dx = 0.0f, dz = 0.0f;
        if (active) {
            if (p.focused_cap) {
                dx = -2000.0f;
                dz = 0.0f;
            } else if (!narrow) {
                dx = 600.0f;
                dz = static_cast<float>((p.fixture % 5) * 40 - 80);
            } else {
                dx = 0.0f;
                dz = 0.0f;
            }
        } else {
            dx = static_cast<float>((c % 5) * 80 - 160);
            dz = static_cast<float>((c % 3) * 100 - 100);
        }
        floating(rdram, va + 0x14, (px + dx) * 100.0f);
        floating(rdram, va + 0x1c, (pz + dz) * 100.0f);
        half(rdram, va + 0x0e, static_cast<int>(c));
        if (active) {
            static const float headings[8][2] = {
                {-1.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {0.0f, 1.0f},
                {0.707f, -0.707f}, {-0.707f, 0.707f}, {0.5f, 0.866f}, {-0.866f, -0.5f}};
            const unsigned h = p.difficulty * 2 + p.direction;
            if (p.focused_cap) {
                floating(rdram, va + 0x40, -1.0f);
                floating(rdram, va + 0x44, 0.0f);
            } else {
                floating(rdram, va + 0x40, headings[(h + p.fixture) % 8][0]);
                floating(rdram, va + 0x44, headings[(h + p.fixture) % 8][1]);
            }
            static const uint32_t speeds[] = {0, 59, 60, 80, 81, 100, 101, 200, 201};
            word(rdram, va + 0x90, p.focused_cap ? 0u : speeds[(p.variant + p.fixture) % 9]);
            constexpr unsigned throttle_count = sizeof(kThrottles) / sizeof(kThrottles[0]);
            half(rdram, va + 0xaa, p.focused_cap ? kThrottles[p.throttle_case % throttle_count]
                                                  : kThrottles[(p.variant + p.fixture) % throttle_count]);
            half(rdram, va + 0xac, (p.fixture & 1u) ? 0x8001 : 1);
            floating(rdram, va + 0xa0, (p.fixture & 1u) ? 0.0f : 8.0f);
            half(rdram, va + 0xae, 0);
            static const int steering[] = {-32768, -20, 0, 20, 32767};
            half(rdram, va + 0xb2, steering[(p.variant + p.fixture) % 5]);
        } else {
            floating(rdram, va + 0x40, 0.5f + static_cast<float>(c % 3) * 0.25f);
            floating(rdram, va + 0x44, -0.5f + static_cast<float>(c % 4) * 0.25f);
            word(rdram, va + 0x90, static_cast<uint32_t>((c * 17 + p.fixture) % 140));
            half(rdram, va + 0xaa, static_cast<int>((c * 19 + p.fixture * 3) % 121));
            half(rdram, va + 0xac, 0);
            floating(rdram, va + 0xa0, 0.0f);
            half(rdram, va + 0xae, 0);
            half(rdram, va + 0xb2, static_cast<int>((c * 11) % 41) - 20);
        }
        floating(rdram, va + 0x6c, static_cast<float>((c % 5) - 2) * 0.5f);
        floating(rdram, va + 0x74, static_cast<float>((c % 4) - 2) * 0.25f);
    }
}

static bool compare_calls(const std::vector<std::array<uint32_t, 16>>& expected,
                          const std::vector<std::array<uint32_t, 16>>& actual, int n, int step) {
    if (expected == actual) return true;
    std::cerr << "race service mismatch case " << n << " step " << step
              << " ref=" << expected.size() << " guest=" << actual.size() << '\n';
    const size_t limit = std::min(expected.size(), actual.size());
    for (size_t i = 0; i < limit; ++i) {
        if (expected[i] != actual[i]) {
            std::cerr << "first differing call " << i << " id ref=" << expected[i][0]
                      << " guest=" << actual[i][0] << '\n';
            break;
        }
    }
    return false;
}

static bool compare_ram(const std::vector<uint8_t>& expected, const std::vector<uint8_t>& actual,
                        int n, int step) {
    if (std::memcmp(expected.data(), actual.data(), 0x7fe000) == 0 &&
        std::memcmp(expected.data() + 0x7ff020, actual.data() + 0x7ff020,
                    expected.size() - 0x7ff020) == 0) return true;
    for (size_t i = 0; i < expected.size(); ++i) {
        if (i >= 0x7fe000 && i < 0x7ff020) continue;
        if (expected[i] != actual[i]) {
            std::cerr << "race RAM mismatch case " << n << " step " << step << " at "
                      << std::hex << (0x80000000u + i) << " reference="
                      << unsigned(expected[i]) << " guest=" << unsigned(actual[i]) << '\n';
            uint32_t left{}, right{};
            std::memcpy(&left, expected.data() + (i & ~size_t(3)), 4);
            std::memcpy(&right, actual.data() + (i & ~size_t(3)), 4);
            std::cerr << "word reference=" << left << " guest=" << right << '\n';
            return false;
        }
    }
    return false;
}

static bool run_case(const std::vector<uint8_t>& base, const Params& p, int steps,
                     unsigned& updates, int case_number) {
    auto initial = base;
    configure_case(initial, p);
    cap_value = p.cap;
    auto reference = initial;
    auto guest = initial;
    recomp_context ref_ctx{};
    recomp_context guest_ctx{};
    ref_ctx.r29 = address(0x807ff000);
    ref_ctx.r31 = address(0x80000000);
    ref_ctx.f_odd = &ref_ctx.f0.u32h;
    guest_ctx.r29 = address(0x807ff000);
    guest_ctx.r31 = address(0x80000000);
    guest_ctx.f_odd = &guest_ctx.f0.u32h;
    unsigned case_queries = 0;
    for (int step = 0; step < steps; ++step) {
        calls.clear();
        reference_cap_queries = 0;
        func_8002D37C_reference(reference.data(), &ref_ctx);
        const auto expected_calls = calls;
        const unsigned expected_queries = reference_cap_queries;
        calls.clear();
        guest_cap_queries = 0;
        func_8002D37C(guest.data(), &guest_ctx);
        if (!compare_calls(expected_calls, calls, case_number, step)) return false;
        if (guest_cap_queries != expected_queries) {
            std::cerr << "race cap query count mismatch case " << case_number
                      << " step " << step << '\n';
            return false;
        }
        if (!compare_ram(reference, guest, case_number, step)) return false;
        case_queries += guest_cap_queries;
        ++updates;
    }
    last_case_queries = case_queries;
    return true;
}

static int pace_mode = 0;       // 0 is the game's own
extern "C" void lambo_rival_option(uint8_t*, recomp_context* ctx) { ctx->r2 = ctx->r4 == 0 ? pace_mode : 0; }

// A car that falls back onto the road from outside the world can have a speed of tens of
// thousands. The ROM looks for cars ahead over a distance that grows with speed, and never
// stops above about 1500, so there is no oracle for this.
static void check_impossible_speed(const std::vector<uint8_t>& base) {
    for (unsigned variant = 0; variant < 4; ++variant) {
        for (unsigned fixture = 0; fixture < 9; ++fixture) {
            Params p{};
            p.cap = 100, p.field_size = 16, p.channel = 9, p.players = 1, p.mode = 2, p.variant = variant, p.fixture = fixture;
            auto memory = base;
            configure_case(memory, p);
            auto* rdram = memory.data();
            const uint32_t car = 0x80910000u + static_cast<uint32_t>(MEM_H(0, address(0x80098398))) * 0x10cu;
            word(rdram, car + 0x90, 39145);
            floating(rdram, car + 0x6c, 475.7f);
            floating(rdram, car + 0x70, 44483.8f);
            recomp_context ctx{};
            ctx.r29 = address(0x807ff000);
            ctx.f_odd = &ctx.f0.u32h;
            calls.clear();
            func_8002D37C(rdram, &ctx);
        }
    }
}

// Two cars on a straight road that is too narrow to pass. Returns the throttle of each
// after a second. The physics do not run, so the cars keep their places.
static std::array<int, 2> throttles(const std::vector<uint8_t>& base, float behind, std::array<int, 2> speeds) {
    Params p{};
    p.cap = 100, p.field_size = 2, p.channel = 1, p.players = 0, p.mode = 2, p.variant = 3;
    auto memory = base;
    configure_case(memory, p);
    auto* rdram = memory.data();
    for (unsigned i = 0; i < 128; ++i) {
        const uint32_t a = 0x80100000u + i * 0x10u;
        floating(rdram, a, 0.0f);
        floating(rdram, a + 4, static_cast<float>(i) * 10.0f);
        half(rdram, a + 8, 6);
        half(rdram, a + 10, 0);
    }
    for (unsigned car = 0; car < 2; ++car) {
        const uint32_t r = 0x80902000u + (car + 1) * 0x84u, v = 0x80910000u + car * 0x10cu;
        const float along = car == 0 ? 4.0f : 4.0f - behind, across = car == 0 ? 1.5f : -1.5f;
        half(rdram, 0x80901100u + (car + 1) * 2u, static_cast<int>(car));
        half(rdram, r + 0x02, 0);
        half(rdram, r + 0x0c, 0);
        half(rdram, r + 0x0e, 5);
        floating(rdram, r + 0x14, along);
        floating(rdram, r + 0x18, across);
        half(rdram, r + 0x2e, 5000);
        half(rdram, r + 0x30, 0);
        half(rdram, r + 0x44, 100);
        half(rdram, r + 0x50, 0);
        half(rdram, v + 0x0e, static_cast<int>(car) + 5);
        floating(rdram, v + 0x14, across * 100.0f);
        floating(rdram, v + 0x1c, (50.0f + along) * 100.0f);
        floating(rdram, v + 0x40, 0.0f);
        floating(rdram, v + 0x44, 1.0f);
        floating(rdram, v + 0x6c, 0.0f);
        floating(rdram, v + 0x74, float(speeds[std::size_t(car)]) * 0.926f);
        word(rdram, v + 0x90, uint32_t(speeds[std::size_t(car)]));
        half(rdram, v + 0xaa, 50);
        half(rdram, v + 0xb2, 0);
    }
    pace_mode = 1;
    for (int update = 0; update < 30; ++update)
        for (unsigned car = 0; car < 2; ++car) {
            half(rdram, 0x800ce6aa, static_cast<int>(car) + 1);
            half(rdram, 0x80098398, static_cast<int>(car));
            recomp_context ctx{};
            ctx.r29 = address(0x807ff000);
            ctx.f_odd = &ctx.f0.u32h;
            calls.clear();
            func_8002D37C(rdram, &ctx);
        }
    pace_mode = 0;
    return {int(MEM_H(0, address(0x80910000u + 0xaa))), int(MEM_H(0, address(0x80910000u + 0x10cu + 0xaa)))};
}

// A driver with a pace of its own waits behind a car that leaves no room. Cars that stand
// beside or behind each other must all start again.
static bool check_waiting(const std::vector<uint8_t>& base) {
    const auto follows = throttles(base, 6.0f, {100, 160});
    const auto beside = throttles(base, 0.0f, {0, 0}), close = throttles(base, 1.0f, {0, 0}), queue = throttles(base, 6.0f, {0, 0});
    const bool right = follows[0] == 100 && follows[1] == 0 && beside[0] == 100 && beside[1] == 100 && close[0] == 100 && close[1] == 100 &&
        queue[0] == 100 && queue[1] == 100;
    if (!right)
        for (const auto& pair : {follows, beside, close, queue}) std::cerr << "throttle of two cars: " << pair[0] << ' ' << pair[1] << '\n';
    return right;
}

int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1] : "Automobili Lamborghini (USA).z64";
    std::FILE* file = std::fopen(path, "rb");
    if (!file) {
        std::cerr << "Cannot read ROM: " << path << '\n';
        return 2;
    }
    std::vector<uint8_t> rom(0x400000);
    const size_t got = std::fread(rom.data(), 1, rom.size(), file);
    std::fclose(file);
    if (got < 0x90c00) {
        std::cerr << "ROM is too small\n";
        return 2;
    }
    const std::vector<uint8_t> base = make_base(rom);
    cap_value = 100;
    check_impossible_speed(base);
#ifndef LAMBO_GUEST_VANILLA
    if (!check_waiting(base)) return 1;
#endif

    unsigned cases = 0;
    unsigned updates = 0;
    unsigned focused_queries = 0;
    // Main matrix: all human/AI channels in native-six and expanded fields,
    // both difficulties and directions, every cap variant and four boundary,
    // link, status and throttle/progress variants per combination.
    for (unsigned cap : {0u, 60u, 100u}) {
        for (unsigned field_size : {6u, 16u}) {
            for (unsigned channel = 1; channel <= field_size; ++channel) {
                for (unsigned difficulty = 0; difficulty < 2; ++difficulty) {
                    for (unsigned direction = 0; direction < 2; ++direction) {
                        for (unsigned variant = 0; variant < 4; ++variant) {
                            Params p{};
                            p.cap = cap;
                            p.field_size = field_size;
                            p.channel = channel;
                            p.difficulty = difficulty;
                            p.direction = direction;
                            p.players = 1 + ((cases + channel) % 4);
                            p.mode = ((cases + channel + variant) % 2) ? 4u : 1u;
                            p.variant = variant;
                            p.fixture = cases;
                            if (!run_case(base, p, 3, updates, static_cast<int>(cases))) {
                                return 1;
                            }
                            ++cases;
                        }
                    }
                }
            }
        }
    }

    // Exhaustive cap sweep at the signed-halfword acceleration seam: every cap
    // 0..100 against throttle values around zero, the old 100 cap and both
    // signed-halfword overflow edges. The fixture keeps the active channel
    // human and speed below 60 so each update reaches the seam.
    constexpr unsigned cap_throttle_count = sizeof(kThrottles) / sizeof(kThrottles[0]);
    for (unsigned cap = 0; cap <= 100; ++cap) {
        for (unsigned ti = 0; ti < cap_throttle_count; ++ti) {
            Params p{};
            p.cap = cap;
            p.field_size = 16;
            p.channel = 1 + (ti % 4);
            p.difficulty = ti % 2;
            p.direction = (cap + ti) % 2;
            p.players = 1 + (cap % 4);
            p.mode = 1;
            p.variant = 3;
            p.fixture = cap;
            p.focused_cap = true;
            p.throttle_case = ti;
            if (!run_case(base, p, 2, updates, static_cast<int>(cases))) return 1;
#ifndef LAMBO_GUEST_VANILLA
            if (last_case_queries == 0) {
                std::cerr << "focused cap fixture did not reach the seam cap=" << cap
                          << " ti=" << ti << " channel=" << p.channel
                          << " difficulty=" << p.difficulty << " direction=" << p.direction
                          << '\n';
                return 1;
            }
#endif
            focused_queries += last_case_queries;
            ++cases;
        }
    }
#ifndef LAMBO_GUEST_VANILLA
    if (focused_queries == 0) {
        std::cerr << "maneuver cap seam was not exercised\n";
        return 1;
    }
#endif

    // Snapshot replay: restoring RAM after a step must reproduce the next
    // step's persistent state and ordered service calls exactly.
    Params replay{};
    replay.cap = 60;
    replay.field_size = 16;
    replay.channel = 5;
    replay.difficulty = 1;
    replay.direction = 0;
    replay.players = 2;
    replay.mode = 1;
    replay.variant = 1;
    replay.fixture = 77;
    auto fixture = base;
    configure_case(fixture, replay);
    cap_value = replay.cap;
    auto snapshot = fixture;
    recomp_context ctx{};
    ctx.r29 = address(0x807ff000);
    ctx.r31 = address(0x80000000);
    ctx.f_odd = &ctx.f0.u32h;
    func_8002D37C(snapshot.data(), &ctx);
    const auto after_first = snapshot;
    calls.clear();
    func_8002D37C(snapshot.data(), &ctx);
    const auto expected_calls = calls;
    const auto expected_state = snapshot;
    auto restored = after_first;
    recomp_context restored_ctx{};
    restored_ctx.r29 = address(0x807ff000);
    restored_ctx.r31 = address(0x80000000);
    restored_ctx.f_odd = &restored_ctx.f0.u32h;
    calls.clear();
    func_8002D37C(restored.data(), &restored_ctx);
    if (calls != expected_calls || !compare_ram(expected_state, restored, 0, 2)) {
        std::cerr << "race snapshot replay mismatch\n";
        return 1;
    }
    updates += 3;

    std::cout << "Race AI parity: " << cases << " fixtures, " << updates
              << " updates; cap seam queries=" << focused_queries
              << "; snapshot replay passed\n";
    return 0;
}
