// Complete USA vehicle physics parity against the independently generated ROM
// oracle. Service stubs record ordered calls, their arguments and the state
// visible at that moment. The stubs stand in for sound, smoke, the engine
// update and the car-to-world rotation, so this is not a driving test.
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "recomp.h"
#include "guest_patch_data.inc"

extern "C" void func_8001EC1C(uint8_t*, recomp_context*);
extern "C" void func_8001EC1C_reference(uint8_t*, recomp_context*);

static gpr address(uint32_t a) { return static_cast<gpr>(static_cast<int32_t>(a)); }
static void byte(uint8_t* rdram, uint32_t a, int v) { MEM_B(0, address(a)) = v; }
static void half(uint8_t* rdram, uint32_t a, int v) { MEM_H(0, address(a)) = v; }
static void word(uint8_t* rdram, uint32_t a, uint32_t v) { MEM_W(0, address(a)) = v; }
static int get_half(uint8_t* rdram, uint32_t a) { return MEM_H(0, address(a)); }
static int get_word(uint8_t* rdram, uint32_t a) { return MEM_W(0, address(a)); }
static void floating(uint8_t* rdram, uint32_t a, float v) {
    uint32_t bits;
    std::memcpy(&bits, &v, 4);
    word(rdram, a, bits);
}
static float get_float(uint8_t* rdram, uint32_t a) {
    const uint32_t bits = static_cast<uint32_t>(MEM_W(0, address(a)));
    float v;
    std::memcpy(&v, &bits, 4);
    return v;
}

constexpr uint32_t kVehicles = 0x80910000u;
constexpr uint32_t kRacers = 0x80902000u;
constexpr uint32_t kWheels = 0x80098478u;
constexpr uint32_t kTireSounds = 0x800bf0c0u;

enum Service { Smoke = 1, EngineUpdate, Rotate, Sound, SquareRoot, Sine, Cosine };
using Call = std::array<uint32_t, 13>;
static std::vector<Call> calls;
static uint32_t current_vehicle;
static uint32_t current_racer;

// RAM the body and its services share. A service must see the same values at
// the same call, not only after the update.
static uint32_t visible_state(const uint8_t* rdram) {
    uint32_t hash = 2166136261u;
    const auto mix = [&](uint32_t start, uint32_t size) {
        for (uint32_t i = 0; i < size; i += 4) {
            uint32_t v;
            std::memcpy(&v, rdram + (start - 0x80000000u) + i, 4);
            hash = (hash ^ v) * 16777619u;
        }
    };
    mix(0x80098390u, 0x1d0);
    mix(0x80098690u, 0x260);
    mix(0x80098ca8u, 0x30);
    mix(0x80098e58u, 0xa4);
    mix(0x80099190u, 4);
    mix(0x8009b198u, 0x50);
    mix(0x800a2ba8u, 0x24);
    mix(0x800a3a28u, 0x30);
    mix(0x800bf0c0u, 0x20);
    mix(0x800ce690u, 0x180);
    mix(current_vehicle, 0x10c);
    mix(current_racer, 0x84);
    return hash;
}

static Call& record(Service id, const uint8_t* rdram) {
    Call entry{};
    entry[0] = id;
    entry[1] = visible_state(rdram);
    calls.push_back(entry);
    return calls.back();
}

extern "C" void func_800139DC(uint8_t* rdram, recomp_context* ctx) {
    Call& entry = record(Smoke, rdram);
    entry[2] = static_cast<uint32_t>(ctx->r4);
    entry[3] = static_cast<uint32_t>(ctx->r5);
    entry[4] = static_cast<uint32_t>(ctx->r6);
    entry[5] = static_cast<uint32_t>(ctx->r7);
    for (int i = 0; i < 7; ++i) entry[6 + i] = static_cast<uint32_t>(MEM_W(0x10 + i * 4, ctx->r29));
    ctx->r2 = static_cast<gpr>((calls.size() * 7) % 30);
}
extern "C" void func_80025834(uint8_t* rdram, recomp_context* ctx) {
    record(EngineUpdate, rdram)[2] = static_cast<uint32_t>(ctx->r4);
}
// Deterministic rotation by the facing pair with a lean from the ground
// normal. The original service's own arithmetic is outside this comparison.
extern "C" void func_80037780(uint8_t* rdram, recomp_context* ctx) {
    record(Rotate, rdram)[2] = static_cast<uint32_t>(ctx->r4);
    const uint32_t vehicle = kVehicles + static_cast<uint32_t>(ctx->r4) * 0x10cu;
    const float s = get_float(rdram, vehicle + 0x40), c = get_float(rdram, vehicle + 0x44);
    const float x = get_float(rdram, 0x8009884cu), y = get_float(rdram, 0x80098890u);
    const float z = get_float(rdram, 0x800988d8u);
    const float wx = x * c + z * s, wz = z * c - x * s;
    floating(rdram, 0x8009884cu, wx);
    floating(rdram, 0x80098890u, y + wx * get_float(rdram, vehicle + 0x20) -
                                     wz * get_float(rdram, vehicle + 0x28));
    floating(rdram, 0x800988d8u, wz);
}
extern "C" void func_80066F84(uint8_t* rdram, recomp_context* ctx) {
    Call& entry = record(Sound, rdram);
    entry[2] = static_cast<uint32_t>(ctx->r4);
    entry[3] = static_cast<uint32_t>(ctx->r5);
    entry[4] = static_cast<uint32_t>(ctx->r6);
    entry[5] = static_cast<uint32_t>(ctx->r7);
    entry[6] = static_cast<uint32_t>(MEM_W(0x10, ctx->r29));
}
static void math_service(Service id, uint8_t* rdram, recomp_context* ctx, float (*f)(float)) {
    record(id, rdram)[2] = ctx->f12.u32l;
    ctx->f0.fl = f(ctx->f12.fl);
}
extern "C" void func_80075720(uint8_t* rdram, recomp_context* ctx) {
    math_service(SquareRoot, rdram, ctx, [](float v) { return std::sqrt(v); });
}
extern "C" void func_80075730(uint8_t* rdram, recomp_context* ctx) {
    math_service(Sine, rdram, ctx, [](float v) { return std::sin(v); });
}
extern "C" void func_800758F0(uint8_t* rdram, recomp_context* ctx) {
    math_service(Cosine, rdram, ctx, [](float v) { return std::cos(v); });
}
// Telemetry for the host; it reads nothing back and writes no guest memory.
extern "C" void lambo_physics_wheel(uint8_t*, recomp_context*) {}
extern "C" void switch_error(const char* name, uint32_t a, uint32_t v) {
    std::cerr << name << " invalid switch " << std::hex << a << ' ' << v << '\n';
    std::abort();
}
extern "C" recomp_func_t* get_function(int32_t vram) {
    std::cerr << "Unexpected get_function " << std::hex << static_cast<uint32_t>(vram) << '\n';
    std::abort();
}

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
    bool chance(unsigned percent) { return below(100) < percent; }
    float range(float low, float high) {
        return low + (high - low) * static_cast<float>(below(100001)) / 100000.0f;
    }
    template <typename T, size_t N> T pick(const T (&values)[N]) { return values[below(N)]; }
};

struct Case {
    unsigned channel;
    unsigned players;
    unsigned difficulty;
    unsigned wear;
    unsigned contact;   // one bit for each wheel
    unsigned seed;
    int steps;
    bool parked = false;
};

static std::vector<uint8_t> make_base(const std::vector<uint8_t>& rom) {
    std::vector<uint8_t> memory(0x924000, 0);
    uint8_t* rdram = memory.data();
    // Constants and tuning tables, then the engine and tire tables.
    for (uint32_t i = 0; i < 0x10000; ++i) byte(rdram, 0x80080000u + i, rom[0x80c00 + i]);
    for (uint32_t i = 0; i < 0x300; ++i) byte(rdram, 0x8013e0f0u + i, rom[0xafae0 + i]);
    for (size_t i = 0; i < sizeof(guest_patch_data); ++i)
        byte(rdram, 0x80801000u + static_cast<uint32_t>(i), guest_patch_data[i]);
    return memory;
}

static uint32_t vehicle_index(const Case& c) { return (c.channel * 5 + c.seed) % 64; }

// Drive the vehicle's inputs between updates the way the vehicle updater and
// ground contact would. Both bodies receive identical writes.
static void drive_inputs(uint8_t* rdram, const Case& c, Random& random) {
    const uint32_t vehicle = kVehicles + vehicle_index(c) * 0x10cu;
    static const float demands[] = {0.0f, 0.5f, 3.0f, 8.0f, 15.0f, 16.0f, 16.0f};
    static const int latches[] = {0, 0, 1, 1, 0x7fff, -32768, -32767};
    static const int steering[] = {-45, -20, -3, -2, 0, 0, 2, 3, 20, 45};
    static const int throttles[] = {0, 5, 9, 20, 28, 60, 100, 32767};
    half(rdram, vehicle + 0x84, static_cast<int>((c.contact << 4) | random.below(16) |
                                                (random.below(8) << 8)));
    for (unsigned w = 0; w < 4; ++w)
        half(rdram, vehicle + 0x86 + w * 2, random.chance(60) ? 0 : static_cast<int>(random.below(8)));
    floating(rdram, vehicle + 0xa0, random.pick(demands));
    half(rdram, vehicle + 0xac, random.pick(latches));
    half(rdram, vehicle + 0xae, random.chance(15) ? 1 : 0);
    half(rdram, vehicle + 0xb2, random.pick(steering));
    half(rdram, vehicle + 0xaa, random.pick(throttles));
    if (!c.parked && random.chance(30)) half(rdram, vehicle + 0xa8, static_cast<int>(random.below(7)));
}

static void configure(std::vector<uint8_t>& memory, const Case& c, Random& random) {
    uint8_t* rdram = memory.data();
    half(rdram, 0x800ce6a4, static_cast<int>(c.players));
    half(rdram, 0x800ce6aa, static_cast<int>(c.channel));
    half(rdram, 0x800ce79c, static_cast<int>(c.difficulty));
    half(rdram, 0x800ce7b0, static_cast<int>(c.wear));

    const uint32_t vehicle = kVehicles + vehicle_index(c) * 0x10cu;
    const uint32_t racer = kRacers + c.channel * 0x84u;
    // Neighbouring records carry a pattern, so a wrong stride is visible.
    for (uint32_t i = 0; i < 64 * 0x10cu; i += 4) word(rdram, kVehicles + i, 0x3f000000u + i * 97u);
    for (uint32_t i = 0; i < 17 * 0x84u; i += 4) word(rdram, kRacers + i, 0x3e800000u + i * 89u);
    for (uint32_t i = 0; i < 4 * 0x2cu; i += 4) floating(rdram, kWheels + i, random.range(-90.0f, 90.0f));

    half(rdram, vehicle + 0x0e, static_cast<int>(c.channel));
    half(rdram, vehicle + 0x12, static_cast<int>(random.below(8)));
    for (unsigned i = 0; i < 3; ++i) floating(rdram, vehicle + 0x14 + i * 4, random.range(-90000.0f, 90000.0f));
    const float lean_x = random.chance(50) ? 0.0f : random.range(-0.4f, 0.4f);
    const float lean_z = random.chance(50) ? 0.0f : random.range(-0.4f, 0.4f);
    floating(rdram, vehicle + 0x20, lean_x);
    floating(rdram, vehicle + 0x24, std::sqrt(1.0f - lean_x * lean_x - lean_z * lean_z));
    floating(rdram, vehicle + 0x28, lean_z);
    const float heading = random.range(-3.2f, 3.2f);
    floating(rdram, vehicle + 0x40, std::sin(heading));
    floating(rdram, vehicle + 0x44, std::cos(heading));
    const float yaw = random.chance(25) ? 0.0f : random.range(-0.12f, 0.12f);
    floating(rdram, vehicle + 0x64, std::sin(yaw));
    floating(rdram, vehicle + 0x68, std::cos(yaw));
    // Rest, creep, normal and extreme speeds; drift angles up to sideways.
    static const float speeds[] = {0.0f, 0.2f, 5.0f, 40.0f, 61.0f, 120.0f, 250.0f, 400.0f, -30.0f};
    const float speed = random.pick(speeds);
    static const float drifts[] = {0.0f, 0.0f, 0.02f, -0.02f, 0.08f, -0.08f, 0.6f, -0.6f, 1.5f};
    const float course = heading + random.pick(drifts);
    floating(rdram, vehicle + 0x6c, std::sin(course) * speed);
    floating(rdram, vehicle + 0x70, random.chance(50) ? 0.0f : random.range(-20.0f, 20.0f));
    floating(rdram, vehicle + 0x74, std::cos(course) * speed);
    for (unsigned i = 0; i < 3; ++i) floating(rdram, vehicle + 0x78 + i * 4, random.range(-0.2f, 0.2f));
    word(rdram, vehicle + 0x90, random.below(300));
    static const float throttle_rates[] = {0.0f, 100.0f, 700.0f, 9000.0f, 60000.0f};
    floating(rdram, vehicle + 0x94, random.pick(throttle_rates));
    static const int torques[] = {0, 40, 200, 600, 1500, 9000, 32767, -300};
    half(rdram, vehicle + 0x9c, random.pick(torques));
    half(rdram, vehicle + 0x9e, static_cast<int>(random.below(9000)));
    half(rdram, vehicle + 0xa8, static_cast<int>(random.below(7)));
    static const float worn[] = {0.01f, 0.3f, 0.7f, 0.85f, 0.95f, 1.0f, 1.4f};
    static const int travels[] = {0, 6144, -6144, 6143, 3000, -3000, -5000, 32767, -32768};
    static const float rates[] = {0.0f, 1.0f, -1.0f, 3.5f, -3.5f, 30.0f, -30.0f, 90.0f, -90.0f};
    for (unsigned w = 0; w < 4; ++w) {
        half(rdram, vehicle + 0xc8 + w * 2, static_cast<int>(random.below(6000)));
        floating(rdram, vehicle + 0xd0 + w * 4, random.pick(worn));
        half(rdram, vehicle + 0xe8 + w * 2, random.pick(travels));
        floating(rdram, vehicle + 0xf8 + w * 4, random.pick(rates));
        half(rdram, kTireSounds + (c.channel * 4 + w) * 2 - 8, static_cast<int>(random.below(8)));
    }

    half(rdram, racer + 0x02, random.chance(20) ? 1 : (random.chance(50) ? 0 : 2));
    floating(rdram, racer + 0x48, random.chance(60) ? 0.0f : random.range(-0.2f, 0.4f));
    floating(rdram, racer + 0x4c, random.chance(60) ? 1.0f : random.range(0.7f, 1.3f));
    half(rdram, racer + 0x52, 0);
    half(rdram, racer + 0x54, random.chance(50) ? static_cast<int>(random.below(3)) : 4800);
    half(rdram, racer + 0x56, static_cast<int>(random.below(500)));
    half(rdram, 0x800986ae + c.channel * 2, random.chance(70) ? 0 : 9);
    half(rdram, 0x800986be + c.channel * 2, 7);
    static const uint32_t intensities[] = {0, 5, 28, 31, 32, 49, 50, 90};
    for (unsigned port = 0; port < 4; ++port) {
        word(rdram, 0x800a3a30 + port * 4, random.below(30));
        word(rdram, 0x800a3a40 + port * 4, random.pick(intensities));
    }
    if (c.parked) {
        // At rest in neutral, no wheel slips and each one ends its slide.
        for (uint32_t offset : {0x64u, 0x6cu, 0x70u, 0x74u}) word(rdram, vehicle + offset, 0);
        half(rdram, vehicle + 0xa8, 0);
        for (unsigned w = 0; w < 4; ++w) half(rdram, kTireSounds + (c.channel * 4 + w) * 2 - 8, 6);
    }
    drive_inputs(rdram, c, random);
}

// Proof that the fixtures reach the behavior the acceptance list names.
static std::map<std::string, unsigned> coverage;
static void observe(uint8_t* before, uint8_t* after, const Case& c) {
    const uint32_t vehicle = kVehicles + vehicle_index(c) * 0x10cu;
    const uint32_t racer = kRacers + c.channel * 0x84u;
    const bool player = c.channel < 5;
    const auto seen = [](const char* name, bool value) { coverage[name] += value; };
    seen("player update", player);
    seen("computer car update", !player);
    const int latch = get_half(before, vehicle + 0xac);
    const float demand = get_float(before, vehicle + 0xa0);
    seen("partial brake", latch > 0 && demand > 0.0f && demand < 16.0f);
    seen("full brake", latch > 0 && demand == 16.0f);
    seen("negative brake latch", latch < 0);
    seen("throttle lifted by wheel spin", get_half(before, vehicle + 0xaa) > get_half(after, vehicle + 0xaa));
    seen("throttle clamped at zero", get_half(before, vehicle + 0xaa) > 0 && get_half(after, vehicle + 0xaa) == 0);
    seen("neutral leaves first gear", get_half(before, vehicle + 0xa8) == 0 && get_half(after, vehicle + 0xa8) == 1);
    if (player) {
        const uint32_t intensity = 0x800a3a40u + (c.channel - 1) * 4;
        const bool changed = get_word(before, intensity) != get_word(after, intensity);
        seen("bump-stop rumble", changed && get_word(after, intensity) == 50);
        seen("slide rumble", changed && get_word(after, intensity) == 28);
        for (unsigned w = 0; w < 4; ++w) {
            const uint32_t sound = kTireSounds + ((c.channel - 1) * 4 + w) * 2;
            const int was = get_half(before, sound), is = get_half(after, sound);
            seen("spin sound start", was == 0 && is == 1);
            seen("spin sound stop", was == 2 && is == 3);
            seen("slide sound start", was == 0 && is == 5);
            seen("slide sound stop", was == 6 && is == 7);
            seen("parked slide sound stop", c.parked && was == 6 && is == 7);
        }
        seen("worn-tire notice", get_half(before, 0x800986ae + c.channel * 2) == 0 &&
                                     get_half(after, 0x800986ae + c.channel * 2) == 16);
    } else {
        seen("computer car tires worn", get_half(before, racer + 0x52) == 0 && get_half(after, racer + 0x52) == 1);
    }
    for (unsigned w = 0; w < 4; ++w) {
        const int travel = get_half(after, vehicle + 0xe8 + w * 2);
        seen("bump stop", travel == 6144);
        seen("droop stop", travel == -6144);
        const float was = get_float(before, vehicle + 0xd0 + w * 4), is = get_float(after, vehicle + 0xd0 + w * 4);
        seen(w < 2 ? "front tire wear" : "rear tire wear", is < was);
        seen("tire floor", is > was);
    }
}

static bool fail(const Case& c, int step) {
    std::cerr << "vehicle physics mismatch: channel=" << c.channel << " players=" << c.players
              << " difficulty=" << c.difficulty << " wear=" << c.wear << " contact=" << std::hex << c.contact
              << std::dec << " seed=" << c.seed << " step=" << step << '\n';
    return false;
}

static bool same_calls(const std::vector<Call>& expected, const std::vector<Call>& actual) {
    if (expected == actual) return true;
    std::cerr << "service calls: reference=" << expected.size() << " guest=" << actual.size() << '\n';
    for (size_t i = 0; i < expected.size() && i < actual.size(); ++i) {
        if (expected[i] == actual[i]) continue;
        std::cerr << "first difference at call " << i << std::hex;
        for (size_t j = 0; j < expected[i].size(); ++j)
            std::cerr << "\n  [" << j << "] reference=" << expected[i][j] << " guest=" << actual[i][j];
        std::cerr << std::dec << '\n';
        break;
    }
    return false;
}

// Only compiler-owned stack scratch is excluded.
constexpr size_t kStackLow = 0x7fe000, kStackHigh = 0x7ff020;
static bool same_ram(const std::vector<uint8_t>& expected, const std::vector<uint8_t>& actual) {
    if (std::memcmp(expected.data(), actual.data(), kStackLow) == 0 &&
        std::memcmp(expected.data() + kStackHigh, actual.data() + kStackHigh,
                    expected.size() - kStackHigh) == 0) return true;
    int shown = 0;
    for (size_t i = 0; i < expected.size() && shown < 8; i += 4) {
        if ((i >= kStackLow && i < kStackHigh) || !std::memcmp(&expected[i], &actual[i], 4)) continue;
        uint32_t left, right;
        std::memcpy(&left, &expected[i], 4);
        std::memcpy(&right, &actual[i], 4);
        std::cerr << std::hex << "RAM " << (0x80000000u + i) << " reference=" << left
                  << " guest=" << right << std::dec << '\n';
        ++shown;
    }
    return false;
}

static void run(void (*body)(uint8_t*, recomp_context*), std::vector<uint8_t>& memory, const Case& c) {
    recomp_context ctx{};
    ctx.r29 = address(0x807ff000);
    ctx.r31 = address(0x80000000);
    ctx.f_odd = &ctx.f0.u32h;
    ctx.r4 = static_cast<gpr>(vehicle_index(c));
    current_vehicle = kVehicles + vehicle_index(c) * 0x10cu;
    current_racer = kRacers + c.channel * 0x84u;
    calls.clear();
    body(memory.data(), &ctx);
}

extern "C" void lambo_rival_option(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }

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
    if (got != rom.size()) {
        std::cerr << "ROM is too small\n";
        return 2;
    }
    const std::vector<uint8_t> base = make_base(rom);
    std::vector<uint8_t> reference = base, guest = base, before = base;

    std::vector<Case> cases;
    unsigned seed = 1;
    // Every channel, difficulty, wear setting and combination of grounded
    // wheels, each over three updates.
    for (unsigned channel = 1; channel <= 16; ++channel)
        for (unsigned difficulty = 0; difficulty < 2; ++difficulty)
            for (unsigned wear = 0; wear < 2; ++wear)
                for (unsigned contact = 0; contact < 16; ++contact)
                    cases.push_back({channel, 1 + seed % 4, difficulty, wear, contact, seed, 3}), ++seed;
    // Grounded cars carry most of the branches. Longer runs let grip, spin,
    // tire wear, yaw and suspension feed back into the next update.
    for (unsigned i = 0; i < 480; ++i)
        cases.push_back({1 + i % 5, 1 + (i / 5) % 4, i / 20 % 2, i % 8 != 0, 15, seed++, 12});

    for (unsigned channel = 1; channel <= 8; ++channel)
        cases.push_back({channel, 1, channel % 2, 1, 15, seed++, 3, true});

    unsigned updates = 0;
    for (const Case& c : cases) {
        Random random{c.seed * 2654435761u + 1u};
        reference = base;
        configure(reference, c, random);
        guest = reference;
        for (int step = 0; step < c.steps; ++step) {
            if (step) {
                Random inputs = random;
                drive_inputs(reference.data(), c, random);
                drive_inputs(guest.data(), c, inputs);
            }
            std::memcpy(before.data() + 0x90000, reference.data() + 0x90000, 0x50000);
            std::memcpy(before.data() + 0x900000, reference.data() + 0x900000, 0x24000);
            run(func_8001EC1C_reference, reference, c);
            const std::vector<Call> expected = calls;
            run(func_8001EC1C, guest, c);
            if (!same_calls(expected, calls) || !same_ram(reference, guest)) return fail(c, step), 1;
            observe(before.data(), reference.data(), c);
            ++updates;
        }
    }

    // Snapshot replay: guest RAM is the whole state of the body.
    const Case replay{2, 1, 1, 1, 15, 77, 1};
    Random random{99u};
    guest = base;
    configure(guest, replay, random);
    run(func_8001EC1C, guest, replay);
    const std::vector<uint8_t> snapshot = guest;
    run(func_8001EC1C, guest, replay);
    const std::vector<Call> expected = calls;
    std::vector<uint8_t> restored = snapshot;
    run(func_8001EC1C, restored, replay);
    if (!same_calls(expected, calls) || !same_ram(guest, restored)) {
        std::cerr << "snapshot replay mismatch\n";
        return 1;
    }

    bool complete = true;
    for (const auto& [name, count] : coverage) {
        std::cout << "  " << name << ": " << count << '\n';
        if (!count) {
            std::cerr << "never exercised: " << name << '\n';
            complete = false;
        }
    }
    if (!complete) return 1;
    std::cout << "Vehicle physics parity: " << cases.size() << " fixtures, " << updates
              << " updates; snapshot replay passed\n";
    return 0;
}
