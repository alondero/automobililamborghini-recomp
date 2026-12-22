// Shared harness for the race-core parity tests. Each test runs a compiled
// guest replacement and its independently generated ROM oracle on identical
// memory and compares every ordered service call and all RAM outside the guest
// stack. Services are deterministic stand-ins, so none of these is a driving
// test. docs/race-core-source.md describes what the comparison proves.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#include "recomp.h"
#include "guest_patch_data.inc"

extern "C" const unsigned int reference_branches[];
extern "C" const int reference_branch_count;

namespace parity {

using Body = void (*)(uint8_t*, recomp_context*);

inline gpr address(uint32_t a) { return static_cast<gpr>(static_cast<int32_t>(a)); }
inline void byte(uint8_t* rdram, uint32_t a, int v) { MEM_B(0, address(a)) = static_cast<int8_t>(v); }
inline void half(uint8_t* rdram, uint32_t a, int v) { MEM_H(0, address(a)) = static_cast<int16_t>(v); }
inline void word(uint8_t* rdram, uint32_t a, uint32_t v) { MEM_W(0, address(a)) = static_cast<int32_t>(v); }
inline int get_half(uint8_t* rdram, uint32_t a) { return MEM_H(0, address(a)); }
inline int get_word(uint8_t* rdram, uint32_t a) { return MEM_W(0, address(a)); }
inline uint32_t bits(float v) { uint32_t b; std::memcpy(&b, &v, 4); return b; }
inline void floating(uint8_t* rdram, uint32_t a, float v) { word(rdram, a, bits(v)); }
inline float get_float(uint8_t* rdram, uint32_t a) {
    const uint32_t b = static_cast<uint32_t>(MEM_W(0, address(a)));
    float v;
    std::memcpy(&v, &b, 4);
    return v;
}

constexpr uint32_t kVehicles = 0x80910000u, kVehicleStride = 0x10c, kVehicleCount = 64;
constexpr uint32_t kRacers = 0x80902000u, kRacerStride = 0x84;
constexpr uint32_t kParts = 0x80918000u, kBodyMap = 0x80901100u;
constexpr uint32_t kGuestStack = 0x807ff000u;
inline uint32_t vehicle(uint32_t index) { return kVehicles + index * kVehicleStride; }
inline uint32_t racer(uint32_t channel) { return kRacers + channel * kRacerStride; }

// Fixed generator: std::mt19937 is portable but its distributions are not.
struct Random {
    uint32_t state;
    uint32_t next() {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }
    unsigned below(unsigned n) { return (next() >> 4) % n; }
    int between(int low, int high) { return low + static_cast<int>(below(static_cast<unsigned>(high - low + 1))); }
    bool chance(unsigned percent) { return below(100) < percent; }
    float range(float low, float high) {
        return low + (high - low) * static_cast<float>(below(100001)) / 100000.0f;
    }
    template <typename T, size_t N> T pick(const T (&values)[N]) { return values[below(N)]; }
    int pick(std::initializer_list<int> values) { return values.begin()[below(static_cast<unsigned>(values.size()))]; }
};

// One ordered service call: identity, a digest of the race state the service
// could see at that moment, and its arguments.
struct Call {
    std::string service;
    uint64_t visible = 0;
    std::vector<uint32_t> arguments;
    bool operator==(const Call& other) const {
        return service == other.service && visible == other.visible && arguments == other.arguments;
    }
};
inline std::vector<Call> calls;

// Fixed scratch, race state and the race tables with their relocated maps.
inline uint64_t visible_state(const uint8_t* rdram) {
    static constexpr struct { uint32_t start, size; } ranges[] = {
        {0x80098200u, 0x1200}, {0x8009b180u, 0x80}, {0x800a2b00u, 0x500}, {0x800a3900u, 0x180},
        {0x800b6780u, 8}, {0x800b9810u, 8}, {0x800bf0c0u, 0x118}, {0x800ce600u, 0x230},
        {0x80900000u, 0x1400}, {kRacers, 17 * kRacerStride + 4}, {kVehicles, kVehicleCount * kVehicleStride},
        {kParts, 0x2000},
        // Object lists, part list and the menu text buffer.
        {0x800a5ee0u, 8}, {0x800a6728u, 16}, {0x801797e0u, 0x40},
    };
    uint64_t hash = 0xcbf29ce484222325ull;
    for (const auto& range : ranges) {
        for (uint32_t i = 0; i < range.size; i += 8) {
            uint64_t v;
            std::memcpy(&v, rdram + (range.start - 0x80000000u) + i, 8);
            hash = (hash ^ v) * 0x9e3779b97f4a7c15ull;
            hash ^= hash >> 29;
        }
    }
    return hash;
}

inline uint32_t low(gpr value) { return static_cast<uint32_t>(value); }
inline uint32_t stacked(uint8_t* rdram, recomp_context* ctx, int offset) {
    return static_cast<uint32_t>(MEM_W(offset, ctx->r29));
}
inline void record(const char* service, const uint8_t* rdram, std::vector<uint32_t> arguments) {
    calls.push_back({service, visible_state(rdram), std::move(arguments)});
}
// A repeatable service result that varies with the call and its arguments.
inline uint32_t reply(uint32_t limit) {
    uint32_t hash = static_cast<uint32_t>(calls.size()) * 2654435761u;
    for (uint32_t argument : calls.back().arguments) hash = (hash ^ argument) * 16777619u;
    return ((hash >> 7) ^ (hash >> 19)) % limit;
}

inline void sound(uint8_t* rdram, recomp_context* ctx) {
    record("sound", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
}
inline void math(const char* name, uint8_t* rdram, recomp_context* ctx, float (*f)(float)) {
    record(name, rdram, {ctx->f12.u32l});
    ctx->f0.fl = f(ctx->f12.fl);
}

// Outcomes of the original's conditional branches seen by any case.
inline std::vector<std::array<bool, 2>> outcomes;

inline std::vector<uint8_t> read_rom(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: " << argv[0] << " ROM\n";
        std::exit(2);
    }
    std::ifstream stream(argv[1], std::ios::binary);
    std::vector<uint8_t> rom((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    if (rom.size() < 0x200000) {
        std::cerr << "Missing or short ROM\n";
        std::exit(2);
    }
    return rom;
}

inline void load(uint8_t* rdram, uint32_t destination, const uint8_t* source, uint32_t size) {
    for (uint32_t i = 0; i < size; ++i) byte(rdram, destination + i, source[i]);
}

// Game constants and tables, race data overlays and the compiled guest data.
inline std::vector<uint8_t> base_image(const std::vector<uint8_t>& rom) {
    std::vector<uint8_t> memory(0x924000, 0);
    uint8_t* rdram = memory.data();
    load(rdram, 0x80080000u, &rom[0x80c00], 0x18000);
    load(rdram, 0x80120000u, &rom[0x919f0], 0x1f000);
    load(rdram, 0x80801000u, guest_patch_data, sizeof(guest_patch_data));
    return memory;
}

// Neighbouring records carry a pattern, so a wrong index or stride is visible.
inline void pattern_tables(uint8_t* rdram) {
    for (uint32_t i = 0; i < kVehicleCount * kVehicleStride; i += 4) word(rdram, kVehicles + i, 0x3f000000u + i * 97u);
    for (uint32_t i = 0; i < 17 * kRacerStride; i += 4) word(rdram, kRacers + i, 0x3e800000u + i * 89u);
}

// RAM that fixtures use. The rest holds no fixture data, so it is not reloaded
// for every case; same_ram() checks at the end that nothing touched it.
// Only compiler-owned stack scratch is excluded from both.
struct Range { size_t low, high; };
constexpr Range kUsed[] = {{0x300, 0x304}, {0x80000, 0x310000}, {0x7ff020, 0x924000}};
constexpr Range kUnused[] = {{0, 0x300}, {0x304, 0x80000}, {0x310000, 0x7fe000}};

inline void copy_used(std::vector<uint8_t>& to, const std::vector<uint8_t>& from) {
    for (const Range& r : kUsed) std::memcpy(to.data() + r.low, from.data() + r.low, r.high - r.low);
}
template <size_t N>
inline bool same_ram(const Range (&ranges)[N], const std::vector<uint8_t>& expected,
                     const std::vector<uint8_t>& actual) {
    int shown = 0;
    for (const Range& r : ranges) {
        if (!std::memcmp(expected.data() + r.low, actual.data() + r.low, r.high - r.low)) continue;
        for (size_t i = r.low; i < r.high && shown < 12; i += 4) {
            uint32_t left, right;
            std::memcpy(&left, &expected[i], 4);
            std::memcpy(&right, &actual[i], 4);
            if (left == right) continue;
            std::cerr << std::hex << "RAM " << (0x80000000u + i) << " reference=" << left
                      << " guest=" << right << std::dec << '\n';
            ++shown;
        }
    }
    return shown == 0;
}

inline bool same_calls(const std::vector<Call>& expected, const std::vector<Call>& actual) {
    if (expected == actual) return true;
    std::cerr << "service calls: reference=" << expected.size() << " guest=" << actual.size() << '\n';
    for (size_t i = 0; i < std::max(expected.size(), actual.size()); ++i) {
        if (i < expected.size() && i < actual.size() && expected[i] == actual[i]) continue;
        for (const auto* side : {&expected, &actual}) {
            std::cerr << (side == &expected ? "reference " : "guest     ") << "call " << i << ": ";
            if (i < side->size()) {
                std::cerr << (*side)[i].service << std::hex << " state=" << (*side)[i].visible;
                for (uint32_t argument : (*side)[i].arguments) std::cerr << ' ' << argument;
                std::cerr << std::dec;
            }
            std::cerr << '\n';
        }
        break;
    }
    return false;
}

// Passes integer arguments: four in registers, the rest on the guest stack.
// Returns the body's integer result.
inline uint32_t run(Body body, std::vector<uint8_t>& memory, const std::vector<uint32_t>& arguments) {
    recomp_context ctx{};
    ctx.r29 = address(kGuestStack);
    ctx.r31 = address(0x80000000u);
    ctx.f_odd = &ctx.f0.u32h;
    gpr* const registers[] = {&ctx.r4, &ctx.r5, &ctx.r6, &ctx.r7};
    for (size_t i = 0; i < arguments.size(); ++i) {
        if (i < 4) *registers[i] = address(arguments[i]);
        else word(memory.data(), kGuestStack + static_cast<uint32_t>(i) * 4, arguments[i]);
    }
    calls.clear();
    body(memory.data(), &ctx);
    return low(ctx.r2);
}

// Configures one case and returns the body's register arguments.
using Configure = std::function<std::vector<uint32_t>(uint8_t* rdram, Random& random, unsigned index)>;

// Runs every case, comparing the integer result when the body returns one, then requires both outcomes of every original branch except
// the listed ones, which cannot happen and are explained in the unit's docs.
// Each entry is a branch address, plus 1 for the taken outcome.
inline int compare(const char* name, Body guest, Body reference, const std::vector<uint8_t>& base,
                   unsigned cases, const Configure& configure, const std::set<uint32_t>& unreachable,
                   unsigned steps = 1, bool returns_value = false) {
    outcomes.assign(static_cast<size_t>(reference_branch_count), {});
    std::vector<uint8_t> expected = base, actual = base;
    size_t total_calls = 0;
    unsigned updates = 0;
    for (unsigned index = 0; index < cases; ++index) {
        Random random{0x6d2b79f5u ^ (index * 2654435761u + 1u)};
        copy_used(expected, base);
        for (unsigned step = 0; step < steps; ++step, ++updates) {
            const std::vector<uint32_t> arguments = configure(expected.data(), random, index * steps + step);
            copy_used(actual, expected);
            const uint32_t expected_result = run(reference, expected, arguments);
            const std::vector<Call> expected_calls = calls;
            const uint32_t result = run(guest, actual, arguments);
            total_calls += expected_calls.size();
            const bool calls_match = same_calls(expected_calls, calls);
            const bool ram_matches = same_ram(kUsed, expected, actual);
            const bool result_matches = !returns_value || expected_result == result;
            if (!result_matches)
                std::cerr << std::hex << "result: reference=" << expected_result << " guest=" << result << std::dec << '\n';
            if (!calls_match || !ram_matches || !result_matches) {
                std::cerr << name << " mismatch in case " << index << " step " << step << '\n';
                return 1;
            }
        }
    }
    if (!same_ram(kUnused, base, expected) || !same_ram(kUnused, base, actual)) {
        std::cerr << name << ": a write outside the fixture's memory\n";
        return 1;
    }
    int missing = 0;
    for (int i = 0; i < reference_branch_count; ++i) {
        for (uint32_t taken = 0; taken < 2; ++taken) {
            const bool listed = unreachable.count(reference_branches[i] + taken) != 0;
            const bool seen = outcomes[static_cast<size_t>(i)][taken];
            if (seen != listed) continue;
            std::cerr << name << (seen ? ": reached an outcome listed as unreachable: "
                                       : ": no case reaches branch outcome ")
                      << std::hex << reference_branches[i] << std::dec << (taken ? " taken" : " not taken") << '\n';
            ++missing;
        }
    }
    if (missing != 0) return 1;
    std::cout << name << " parity passed: " << updates << " updates, " << total_calls
              << " ordered service calls, " << reference_branch_count * 2 - static_cast<int>(unreachable.size())
              << " branch outcomes\n";
    return 0;
}

}  // namespace parity

extern "C" int reference_branch(int index, int taken) {
    parity::outcomes[static_cast<size_t>(index)][taken ? 1 : 0] = true;
    return taken;
}
extern "C" void switch_error(const char* name, uint32_t a, uint32_t v) {
    std::cerr << name << " invalid switch " << std::hex << a << ' ' << v << '\n';
    std::abort();
}
extern "C" recomp_func_t* get_function(int32_t vram) {
    std::cerr << "Unexpected get_function " << std::hex << static_cast<uint32_t>(vram) << '\n';
    std::abort();
}
