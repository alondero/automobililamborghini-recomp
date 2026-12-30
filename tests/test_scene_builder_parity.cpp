// Complete USA scene-builder parity against the independently generated ROM
// oracle. Both bodies run on identical guest RAM. The comparison covers all
// persistent RAM (so every display-list command, matrix, light slot and
// scratch global), and the ordered service and seam calls with arguments.
// Service stubs are deterministic; this is not a renderer test.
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

extern "C" void func_8000A6C0(uint8_t*, recomp_context*);
extern "C" void func_8000A6C0_reference(uint8_t*, recomp_context*);

namespace {

#ifdef LAMBO_GUEST_VANILLA
constexpr bool kVanilla = true;     // the guest and the oracle make no host call
#else
constexpr bool kVanilla = false;
#endif
using Call = std::array<uint32_t, 13>;
std::vector<Call> calls;

// What the port's enhancements do at each seam. Stock is every flag clear.
struct Seams {
    bool no_lod = false;   // scenery in all modes, widened row walk, nearest car models
    bool imported = false; // World Driver Championship row residuals and near rows
    bool weather = false;  // rain road and spray producers append display lists
    bool tags = false;     // interpolation tags bracket each object
};
Seams seams;
std::array<float, 30> authored_radius;
std::vector<int16_t> widened_row;
int widened_count = -1;
unsigned segment_count = 0;

constexpr uint32_t kObjects = 0x80910000u;
constexpr uint32_t kNodes = 0x80918000u;
constexpr uint32_t kMatrices = 0x800a6738u;
constexpr uint32_t kCursor = 0x800a39ccu;
constexpr uint32_t kDisplayList = 0x80300000u;
constexpr uint32_t kHeader = 0x80200000u;
constexpr uint32_t kLights = 0x80201000u;
constexpr uint32_t kModels = 0x80210000u;
constexpr uint32_t kSegments = 0x80220000u;
constexpr uint32_t kPoints = 0x80230000u;
constexpr uint32_t kRows = 0x80240000u;
constexpr uint32_t kStack = 0x807ff000u;
constexpr size_t kScratchBegin = 0x7fe000;
constexpr size_t kScratchEnd = 0x7ff020;
constexpr unsigned kSegmentCounts[6] = {25, 29, 30, 75, 55, 67};

gpr address(uint32_t a) { return static_cast<gpr>(static_cast<int32_t>(a)); }
void half(uint8_t* rdram, uint32_t a, int v) { MEM_H(0, address(a)) = static_cast<int16_t>(v); }
int read_half(uint8_t* rdram, uint32_t a) { return MEM_H(0, address(a)); }
void word(uint8_t* rdram, uint32_t a, uint32_t v) { MEM_W(0, address(a)) = static_cast<int32_t>(v); }
uint32_t read_word(uint8_t* rdram, uint32_t a) { return static_cast<uint32_t>(MEM_W(0, address(a))); }
void byte(uint8_t* rdram, uint32_t a, int v) { MEM_B(0, address(a)) = static_cast<int8_t>(v); }
uint32_t bits(float v) {
    uint32_t out;
    std::memcpy(&out, &v, 4);
    return out;
}
void floating(uint8_t* rdram, uint32_t a, float v) { word(rdram, a, bits(v)); }

void note(std::initializer_list<uint32_t> values) {
    Call call{};
    std::copy(values.begin(), values.end(), call.begin());
    calls.push_back(call);
}

void append(uint8_t* rdram, uint32_t word0, uint32_t word1) {
    const uint32_t cursor = read_word(rdram, kCursor);
    word(rdram, cursor, word0);
    word(rdram, cursor + 4, word1);
    word(rdram, kCursor, cursor + 8);
}

// Seam behavior shared by the oracle's frozen hooks and the guest's host
// calls. Each records its arguments first.
void seam_begin(uint8_t*) { note({20}); }
void seam_end(uint8_t*) { note({21}); }
void seam_object_begin(uint8_t* rdram, uint32_t object) {
    note({22, object});
    if (!seams.tags) return;
    append(rdram, 0xe4000001u, 0);
    append(rdram, 0xe4000002u, 0x10000000u | (static_cast<uint32_t>(read_half(rdram, 0x800ce6a6) & 3) << 16) | object);
    append(rdram, 0xe4000003u, read_half(rdram, kObjects + object * 0x10cu) & 8);
}
// The port's own span around a brake lamp. The original has none to compare with, so
// it is only counted: once for each car that draws a fifth part.
unsigned lamp_spans = 0;
bool lamp_open = false;
void seam_object_end(uint8_t* rdram) {
    if (lamp_open) {
        lamp_open = false;
        return;
    }
    note({23});
    if (seams.tags) append(rdram, 0xe4000004u, 0);
}
int32_t seam_object_distance(uint8_t*, int32_t distance) {
    note({24, static_cast<uint32_t>(distance)});
    return seams.no_lod ? 0 : distance;
}
void seam_visibility_begin(uint8_t* rdram) {
    note({25});
    // The port rewrites the radius table and both cone cosines every walk.
    for (unsigned i = 0; i < 30; ++i)
        floating(rdram, 0x80088fd0u + i * 4, seams.no_lod ? authored_radius[i] * 1.5f : authored_radius[i]);
    const double cone = seams.no_lod ? 0.75 : 0.886;
    uint64_t cone_bits;
    std::memcpy(&cone_bits, &cone, 8);
    for (uint32_t a : {0x8008d8c0u, 0x8008d8c8u}) {
        word(rdram, a, static_cast<uint32_t>(cone_bits >> 32));
        word(rdram, a + 4, static_cast<uint32_t>(cone_bits));
    }
}
void seam_road(uint8_t* rdram, uint32_t segment) {
    note({26, segment});
    if (seams.weather) append(rdram, 0x06000000u, segment ^ 0x00700000u);
}
uint32_t seam_scenery(uint8_t*, uint32_t authored) {
    note({27, authored});
    return seams.no_lod ? 1u : authored;
}
int32_t seam_row_entry(uint8_t* rdram, int32_t authored, int32_t slot) {
    note({28, static_cast<uint32_t>(authored), static_cast<uint32_t>(slot)});
    if (!seams.no_lod) {
        widened_count = -1;
        return authored;
    }
    if (slot == 0) {
        // Authored entries first, including their negative holes, then every
        // other segment once.
        const int camera = read_half(rdram, 0x800bf1cc);
        widened_row.clear();
        std::vector<bool> listed(segment_count, false);
        listed[static_cast<size_t>(camera)] = true;
        for (unsigned i = 0; i < 10; ++i) {
            const int entry = read_half(rdram, kRows + static_cast<uint32_t>(camera) * 20 + i * 2);
            widened_row.push_back(static_cast<int16_t>(entry));
            if (entry >= 0) listed[static_cast<size_t>(entry)] = true;
        }
        for (unsigned i = 0; i < segment_count; ++i)
            if (!listed[i]) widened_row.push_back(static_cast<int16_t>(i));
        widened_count = static_cast<int>(widened_row.size());
    }
    if (slot < 0 || slot >= widened_count) return -1;
    return widened_row[static_cast<size_t>(slot)];
}
uint32_t seam_row_more(uint8_t*, uint32_t authored, int32_t next) {
    note({29, authored, static_cast<uint32_t>(next)});
    if (!seams.no_lod || widened_count < 0) return authored;
    return next < widened_count ? 1u : 0u;
}
int32_t seam_row_residual(uint8_t*, uint32_t segment, uint32_t axis) {
    note({30, segment, axis});
    if (!seams.imported) return 0;
    const uint32_t row = (segment - kSegments) / 64;
    return static_cast<int32_t>((row * 37 + axis * 911) % 4001) - 2000;
}
uint32_t seam_near_row(uint8_t* rdram) {
    note({31});
    if (!seams.imported) return 0;
    const unsigned camera = static_cast<unsigned>(read_half(rdram, 0x800bf1cc));
    const unsigned candidate = static_cast<unsigned>(read_half(rdram, 0x8009869c));
    const unsigned distance = (candidate + segment_count - camera) % segment_count;
    return distance <= 2 || distance >= segment_count - 2;
}
uint32_t seam_drawn_slot(uint8_t*, uint32_t count) {
    note({32, count});
    return seams.no_lod && static_cast<int32_t>(count) > 20 ? 20u : count;
}
void seam_spray(uint8_t* rdram, uint32_t object) {
    note({33, object});
    if (seams.weather) append(rdram, 0x06000000u, 0x80500000u + object * 0x40u);
}

void fill_matrix(uint8_t* rdram, uint32_t matrix, uint32_t seed) {
    for (unsigned i = 0; i < 16; ++i) word(rdram, matrix + i * 4, seed * 0x9e3779b1u + i * 0x01000193u);
}

} // namespace

extern "C" {
void scene_reference_begin(uint8_t* rdram) { seam_begin(rdram); }
void scene_reference_end(uint8_t* rdram) { seam_end(rdram); }
void scene_reference_object_begin(uint8_t* rdram, uint32_t object) { seam_object_begin(rdram, object); }
void scene_reference_object_end(uint8_t* rdram) { seam_object_end(rdram); }
int32_t scene_reference_object_distance(uint8_t* rdram, int32_t d) { return seam_object_distance(rdram, d); }
void scene_reference_visibility_begin(uint8_t* rdram) { seam_visibility_begin(rdram); }
void scene_reference_road(uint8_t* rdram, uint32_t segment) { seam_road(rdram, segment); }
uint32_t scene_reference_scenery(uint8_t* rdram, uint32_t authored) { return seam_scenery(rdram, authored); }
int32_t scene_reference_row_entry(uint8_t* rdram, int32_t authored, int32_t slot) { return seam_row_entry(rdram, authored, slot); }
uint32_t scene_reference_row_more(uint8_t* rdram, uint32_t authored, int32_t next) { return seam_row_more(rdram, authored, next); }
int32_t scene_reference_row_residual(uint8_t* rdram, uint32_t segment, uint32_t axis) { return seam_row_residual(rdram, segment, axis); }
uint32_t scene_reference_near_row(uint8_t* rdram) { return seam_near_row(rdram); }
uint32_t scene_reference_drawn_slot(uint8_t* rdram, uint32_t count) { return seam_drawn_slot(rdram, count); }
void scene_reference_spray(uint8_t* rdram, uint32_t object) { seam_spray(rdram, object); }

// Guest side: o32 arguments in a0..a3, word results sign-extended in v0.
static gpr result(uint32_t value) { return static_cast<gpr>(static_cast<int32_t>(value)); }
static uint32_t arg(gpr value) { return static_cast<uint32_t>(value); }
void lambo_scene_begin(uint8_t* rdram, recomp_context*) { seam_begin(rdram); }
void lambo_scene_end(uint8_t* rdram, recomp_context*) { seam_end(rdram); }
void lambo_scene_object_begin(uint8_t* rdram, recomp_context* ctx) { seam_object_begin(rdram, arg(ctx->r4)); }
void lambo_scene_lamp_begin(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t car = kObjects + arg(ctx->r4) * 0x10cu;
    int part = read_half(rdram, car + 2);
    for (int wheel = 0; wheel < 4; ++wheel) part = read_half(rdram, kNodes + static_cast<uint32_t>(part) * 64 + 2);
    if (lamp_open || !(read_half(rdram, car) & 8) || part < 0 || part != read_half(rdram, 0x800986a0u)) {
        std::cerr << "a lamp span around something else\n";
        std::exit(1);
    }
    lamp_open = true;
    ++lamp_spans;
}
void lambo_scene_object_end(uint8_t* rdram, recomp_context*) { seam_object_end(rdram); }
void lambo_scene_object_distance(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = result(static_cast<uint32_t>(seam_object_distance(rdram, static_cast<int32_t>(ctx->r4))));
}
// The oracle's hook rewrites the tables that the original code then reads. The guest
// source asks for the values instead. Rewriting here too keeps the RAM comparable.
void lambo_scene_radius(uint8_t* rdram, recomp_context* ctx) {
    seam_visibility_begin(rdram);
    ctx->f0.u32l = read_word(rdram, 0x80088fd0u + arg(ctx->r5) * 20 + arg(ctx->r6) * 4);
}
// The original's place in the car; the oracle has no other.
void lambo_race_camera_orbit(uint8_t*, recomp_context* ctx) { ctx->f0.fl = 0.0f; }
void lambo_scene_cone(uint8_t*, recomp_context* ctx) { ctx->f0.d = seams.no_lod ? 0.75 : 0.886; }
void lambo_scene_road(uint8_t* rdram, recomp_context* ctx) { seam_road(rdram, arg(ctx->r4)); }
void lambo_scene_scenery(uint8_t* rdram, recomp_context* ctx) { ctx->r2 = result(seam_scenery(rdram, arg(ctx->r4))); }
void lambo_scene_row_entry(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = result(static_cast<uint32_t>(seam_row_entry(rdram, static_cast<int32_t>(ctx->r4), static_cast<int32_t>(ctx->r5))));
}
void lambo_scene_row_more(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = result(seam_row_more(rdram, arg(ctx->r4), static_cast<int32_t>(ctx->r5)));
}
void lambo_scene_row_residual(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = result(static_cast<uint32_t>(seam_row_residual(rdram, arg(ctx->r4), arg(ctx->r5))));
}
void lambo_scene_near_row(uint8_t* rdram, recomp_context* ctx) { ctx->r2 = result(seam_near_row(rdram)); }
void lambo_scene_drawn_slot(uint8_t* rdram, recomp_context* ctx) { ctx->r2 = result(seam_drawn_slot(rdram, arg(ctx->r4))); }
void lambo_scene_spray(uint8_t* rdram, recomp_context* ctx) { seam_spray(rdram, arg(ctx->r4)); }

// Existing guest services. Matrix builders leave a recognisable pattern in
// the destination so matrix-slot use is part of the RAM comparison.
void func_80075720(uint8_t*, recomp_context* ctx) {
    note({1, ctx->f12.u32l});
    ctx->f0.fl = std::sqrt(ctx->f12.fl);
}
void func_80075278(uint8_t* rdram, recomp_context* ctx) {
    note({2, arg(ctx->r4), arg(ctx->r5), arg(ctx->r6), arg(ctx->r7)});
    fill_matrix(rdram, arg(ctx->r4), arg(ctx->r5) ^ (arg(ctx->r6) << 1) ^ (arg(ctx->r7) << 2));
}
void func_80076024(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t z = read_word(rdram, arg(ctx->r29) + 0x10);
    note({3, arg(ctx->r4), arg(ctx->r5), arg(ctx->r6), arg(ctx->r7), z});
    fill_matrix(rdram, arg(ctx->r4), arg(ctx->r5) ^ (arg(ctx->r6) << 3) ^ (arg(ctx->r7) << 5) ^ (z << 7));
}
void func_80045BDC(uint8_t* rdram, recomp_context* ctx) {
    Call call{};
    call[0] = 4;
    call[1] = arg(ctx->r4);
    call[2] = arg(ctx->r5);
    call[3] = arg(ctx->r6);
    call[4] = arg(ctx->r7);
    for (unsigned i = 0; i < 7; ++i) call[5 + i] = read_word(rdram, arg(ctx->r29) + 0x10 + i * 4);
    calls.push_back(call);
    append(rdram, 0x06000000u, call[1]);
}
void switch_error(const char* name, uint32_t a, uint32_t v) {
    std::cerr << name << " invalid switch " << std::hex << a << ' ' << v << '\n';
    std::abort();
}
recomp_func_t* get_function(int32_t vram) {
    std::cerr << "Unexpected get_function " << std::hex << static_cast<uint32_t>(vram) << '\n';
    std::abort();
}
}

namespace {

struct Random {
    uint32_t state;
    uint32_t next() {
        state = state * 1664525u + 1013904223u;
        return state >> 8;
    }
    unsigned below(unsigned n) { return next() % n; }
    bool chance(unsigned percent) { return below(100) < percent; }
    float between(float low, float high) { return low + (high - low) * static_cast<float>(below(10001)) / 10000.0f; }
};

struct Params {
    unsigned circuit;
    unsigned players;
    unsigned cars;     // 6 native, 16 expanded
    bool reverse;      // camera travels against the segment order
    unsigned edge;     // culling boundary variant
    Seams seams;
    uint32_t seed;
};

std::vector<uint8_t> make_base(const std::vector<uint8_t>& rom) {
    std::vector<uint8_t> memory(0x924000, 0);
    auto* rdram = memory.data();
    // Main-image data at 0x80080000..0x8008ffff supplies the radius table,
    // detail bias table and the float/double constants the body reads.
    for (size_t off = 0x80c00; off < 0x90c00; ++off)
        byte(rdram, 0x80080000u + static_cast<uint32_t>(off - 0x80c00), rom[off]);
    for (size_t i = 0; i < sizeof(guest_patch_data); ++i)
        byte(rdram, 0x80801000u + static_cast<uint32_t>(i), guest_patch_data[i]);
    for (unsigned i = 0; i < 30; ++i) {
        uint32_t raw = read_word(rdram, 0x80088fd0u + i * 4);
        std::memcpy(&authored_radius[i], &raw, 4);
    }
    return memory;
}

void ring(unsigned index, unsigned count, float radius, float& x, float& z) {
    const double angle = 6.283185307179586 * index / count;
    x = static_cast<float>(radius * std::cos(angle));
    z = static_cast<float>(radius * std::sin(angle));
}

// One synthetic race: a track root, cars with wheel nodes and attached
// child objects, and assorted scenery. Returns the first object of the list.
int configure_case(std::vector<uint8_t>& memory, const Params& p) {
    auto* rdram = memory.data();
    Random random{p.seed * 2654435761u + 12345u};
    const unsigned segments = kSegmentCounts[p.circuit];
    segment_count = segments;

    half(rdram, 0x800ce794, static_cast<int>(p.circuit));
    half(rdram, 0x800ce6a4, static_cast<int>(p.players));
    half(rdram, 0x800ce6b4, static_cast<int>(random.below(6)));
    half(rdram, 0x800ce6b0, random.chance(40) ? -1 : static_cast<int>(random.below(3)));
    half(rdram, 0x800ce6a8, static_cast<int>(1 + random.below(p.cars)));
    half(rdram, 0x800ce78c, static_cast<int>(2 + random.below(4)));
    half(rdram, 0x80098732, static_cast<int>(random.below(6)));
    half(rdram, 0x8008c184, static_cast<int>(random.below(4)));
    word(rdram, 0x80098238, kHeader);
    word(rdram, kCursor, kDisplayList);
    half(rdram, 0x800986b8, static_cast<int>(random.below(3)));
    half(rdram, 0x800a2fba, static_cast<int>(random.below(2)));
    half(rdram, 0x800a2fa0, -1);
    floating(rdram, 0x800a2fa4, 1.0f);
    half(rdram, 0x800b6742, 0);
    // Noise in the matrix pool exposes any word a hand-built rotation leaves.
    for (unsigned i = 0; i < 420; ++i) fill_matrix(rdram, kMatrices + i * 64, 0x5000u + i + p.seed);

    // Track light sets and their per-slot setup lists.
    for (unsigned i = 0; i < 8; ++i) {
        word(rdram, kHeader + 0x1d4 + i * 0x1c, kLights + i * 0x28);
        for (unsigned b = 0; b < 0x28; ++b) byte(rdram, kLights + i * 0x28 + b, static_cast<int>(random.below(256)));
    }
    for (unsigned i = 0; i < 64; ++i) {
        word(rdram, 0x80120990u + i * 4, 0x80400000u + i * 0x100);
        word(rdram, 0x80120a90u + i * 4, 0x80410000u + i * 0x100);
    }
    for (unsigned i = 0; i < 20; ++i) {
        word(rdram, kHeader + 0x244 + i * 4, 0x80420000u + i * 0x1000);
        word(rdram, kHeader + 0x24c + i * 4, 0x80430000u + i * 0x1000);
    }

    // Track: segments on a ring with sixteen outline points each.
    const float ring_radius = 14000.0f + 2500.0f * static_cast<float>(p.circuit);
    word(rdram, 0x800bf1c0, kPoints);
    word(rdram, 0x800ce678, kRows);
    for (unsigned s = 0; s < segments; ++s) {
        const uint32_t record = kSegments + s * 64;
        float x, z;
        ring(s, segments, ring_radius, x, z);
        word(rdram, record + 0x00, random.next());
        word(rdram, record + 0x04, 0x80600000u + s * 0x300);
        word(rdram, record + 0x08, 0x80610000u + s * 0x300);
        word(rdram, record + 0x0c, random.chance(70) ? 0x80620000u + s * 0x300 : 0u);
        half(rdram, record + 0x10, static_cast<int>(x));
        half(rdram, record + 0x12, static_cast<int>(z));
        for (unsigned i = 0; i < 16; ++i) {
            const unsigned point = s * 16 + i;
            half(rdram, record + 0x20 + i * 2, static_cast<int>(point));
            half(rdram, kPoints + point * 16, static_cast<int>(random.below(6001)) - 3000);
            half(rdram, kPoints + point * 16 + 2, static_cast<int>(random.below(65536)) - 32768);
            half(rdram, kPoints + point * 16 + 4, static_cast<int>(random.below(6001)) - 3000);
        }
        // Authored rows: neighbours first, then far segments, with holes.
        for (unsigned i = 0; i < 10; ++i) {
            int entry;
            if (random.chance(20)) entry = -1 - static_cast<int>(random.below(3));
            else if (i < 5) entry = static_cast<int>((s + segments + i - 2 + (i >= 2 ? 1 : 0)) % segments);
            else entry = static_cast<int>(random.below(segments));
            half(rdram, kRows + s * 20 + i * 2, entry);
        }
    }

    // Viewports. Each camera sits near its own segment and looks along or
    // against the ring; edge variants put it exactly on a point or segment.
    for (unsigned view = 0; view <= 4; ++view) {
        const unsigned segment = (p.seed * 7 + view * 5) % segments;
        float x, z, nx, nz;
        ring(segment, segments, ring_radius, x, z);
        ring((segment + (p.reverse ? segments - 1 : 1)) % segments, segments, ring_radius, nx, nz);
        float fx = nx - x, fz = nz - z;
        const float length = std::sqrt(fx * fx + fz * fz);
        fx /= length;
        fz /= length;
        if (p.edge == 1) {
            // Sideways: half the row falls on each side of the view axis.
            const float side = fx;
            fx = -fz;
            fz = side;
        } else if (p.edge == 2) {
            fx = 0.0f;
            fz = 0.0f;
        }
        const float jitter = p.edge == 3 ? 0.0f : 900.0f;
        half(rdram, 0x800a2f28u + view * 2, static_cast<int>(segment));
        floating(rdram, 0x80900600u + view * 4, x + random.between(-jitter, jitter));
        floating(rdram, 0x80900700u + view * 4, random.between(0.0f, 400.0f));
        floating(rdram, 0x80900800u + view * 4, z + random.between(-jitter, jitter));
        floating(rdram, 0x80900c00u + view * 4, fz);
        floating(rdram, 0x80900d00u + view * 4, fx);
        half(rdram, 0x80900100u + view * 2, static_cast<int>(random.below(200)));
    }

    // Distance-selected models with ascending thresholds.
    for (unsigned m = 0; m < 48; ++m) {
        const uint32_t model = kModels + m * 0x30;
        unsigned threshold = random.below(12);
        for (unsigned i = 0; i < 8; ++i) {
            threshold += 1 + random.below(60);
            half(rdram, model + i * 2, static_cast<int>(threshold));
            word(rdram, model + 0x10 + i * 4, 0x80700000u + m * 0x1000 + i * 0x80);
        }
        if (m % 11 == 10) half(rdram, model + 14, 0xffff); // threshold above every s16 distance
    }

    unsigned next_object = 0;
    unsigned next_node = 0;
    std::vector<int> order;
    auto new_object = [&]() {
        const unsigned index = next_object++;
        const uint32_t a = kObjects + index * 0x10cu;
        for (unsigned i = 0; i < 0x10c; i += 4) word(rdram, a + i, random.next() << 8 | random.below(256));
        half(rdram, a + 0x02, -1);
        half(rdram, a + 0x06, -1);
        half(rdram, a + 0x58, -1);
        half(rdram, a + 0x56, 0);
        half(rdram, a + 0x0c, static_cast<int>(random.below(32)));
        half(rdram, a + 0x0e, static_cast<int>(random.below(9)));
        half(rdram, a + 0x10, static_cast<int>(random.below(8)) << 3);
        for (unsigned i = 0; i < 6; ++i) floating(rdram, a + 0x38 + i * 4, random.between(-1.0f, 1.0f));
        for (unsigned i = 0; i < 3; ++i) half(rdram, a + 0x50 + i * 2, static_cast<int>(random.below(65536)) - 32768);
        word(rdram, a + 0x90, random.chance(50) ? 0u : random.below(300));
        half(rdram, a + 0xb6, static_cast<int>(random.below(8)));
        half(rdram, a + 0xb8, static_cast<int>(random.below(4)));
        // A negative scale keeps the float-to-byte conversion honest for
        // negative in-range products.
        static const float scales[] = {1.0f, 1.0f, 0.5f, 0.25f, 0.8f, 0.0f, -0.5f};
        floating(rdram, a + 0xbc, scales[random.below(7)]);
        for (unsigned i = 0; i < 4; ++i) half(rdram, a + 0xc0 + i * 2, static_cast<int>(random.below(4096)));
        return index;
    };
    auto place = [&](unsigned index, float x, float y, float z) {
        const uint32_t a = kObjects + index * 0x10cu;
        floating(rdram, a + 0x14, x);
        floating(rdram, a + 0x18, y);
        floating(rdram, a + 0x1c, z);
    };
    auto add_nodes = [&](unsigned object, unsigned count, bool detail) {
        int previous = -1;
        for (unsigned i = 0; i < count; ++i) {
            const unsigned index = next_node++;
            const uint32_t a = kNodes + index * 64;
            for (unsigned b = 0; b < 64; b += 4) word(rdram, a + b, random.next() << 8 | random.below(256));
            half(rdram, a + 0x00, static_cast<int>(random.chance(30) ? read_half(rdram, 0x80901102) : static_cast<int>(object)));
            half(rdram, a + 0x02, -1);
            unsigned flags = random.below(0x80);
            if (detail) flags = (flags | 4u) & ~0x40u;
            if (random.chance(10)) flags |= 0x40u;
            half(rdram, a + 0x0c, static_cast<int>(flags));
            word(rdram, a + 0x08, (flags & 4u) ? kModels + random.below(48) * 0x30 : 0x80780000u + index * 0x100);
            if (previous < 0) half(rdram, kObjects + object * 0x10cu + 0x02, static_cast<int>(index));
            else half(rdram, kNodes + static_cast<uint32_t>(previous) * 64 + 0x02, static_cast<int>(index));
            previous = static_cast<int>(index);
        }
    };

    // The track root.
    const unsigned root = new_object();
    half(rdram, kObjects + root * 0x10cu, 0x201 | (random.chance(50) ? 0x400 : 0));
    word(rdram, kObjects + root * 0x10cu + 0x08, kSegments);
    place(root, 0.0f, 0.0f, 0.0f);
    if (random.chance(30)) add_nodes(root, 1, false);
    order.push_back(static_cast<int>(root));

    // Cars: a body with wheel nodes, a matrix-sharing child and a textured one.
    for (unsigned car = 0; car < p.cars && next_object + 3 < 64 && next_node + 5 < 128; ++car) {
        const unsigned body = new_object();
        const unsigned segment = (p.seed * 7 + car * 3) % segments;
        float x, z;
        ring(segment, segments, ring_radius, x, z);
        const float spread = car % 4 == 3 ? 60000.0f : 4000.0f;
        place(body, x + random.between(-spread, spread), random.between(0.0f, 300.0f), z + random.between(-spread, spread));
        half(rdram, kObjects + body * 0x10cu, 0x09 | (random.chance(15) ? 0x02 : 0));
        word(rdram, kObjects + body * 0x10cu + 0x08, kModels + random.below(48) * 0x30);
        half(rdram, kObjects + body * 0x10cu + 0x0e, static_cast<int>(car + 1));
        half(rdram, 0x80901100u + (car + 1) * 2, static_cast<int>(body));
        add_nodes(body, random.chance(30) ? 5 : 4, true);   // wheels, and a brake lamp
        order.push_back(static_cast<int>(body));
        if (car < 8 || random.chance(50)) {
            const unsigned child = new_object();
            static const int kinds[] = {0x05, 0x45, 0x41, 0x25, 0x61, 0x35, 0x15, 0x04, 0x4d, 0x49};
            const int kind = kinds[random.below(10)];
            half(rdram, kObjects + child * 0x10cu, kind);
            half(rdram, kObjects + child * 0x10cu + 0x58, static_cast<int>(body));
            word(rdram, kObjects + child * 0x10cu + 0x08,
                 (kind & 8) ? kModels + random.below(48) * 0x30 : 0x80790000u + child * 0x100);
            place(child, x, 0.0f, z);
            add_nodes(child, 1 + random.below(2), random.chance(60));
            order.push_back(static_cast<int>(child));
        }
    }
    half(rdram, 0x80901100u, static_cast<int>(root));

    // Scenery: plain, far, always-drawn, animated and inactive records.
    while (next_object < 62 && next_node + 3 < 128) {
        const unsigned index = new_object();
        static const int kinds[] = {0x01, 0x01, 0x02, 0x401, 0x801, 0x801, 0xc01, 0x00, 0x08, 0x21, 0x11, 0x101, 0x09};
        const int kind = kinds[random.below(13)];
        half(rdram, kObjects + index * 0x10cu, kind);
        word(rdram, kObjects + index * 0x10cu + 0x08,
             (kind & 8) ? kModels + random.below(48) * 0x30 : 0x807a0000u + index * 0x100);
        const unsigned segment = random.below(segments);
        float x, z;
        ring(segment, segments, ring_radius, x, z);
        const float spread = random.chance(30) ? 70000.0f : 9000.0f;
        place(index, x + random.between(-spread, spread), random.between(0.0f, 2000.0f), z + random.between(-spread, spread));
        if (random.chance(50)) half(rdram, kObjects + index * 0x10cu + 0x58, static_cast<int>(1 + random.below(next_object - 1)));
        add_nodes(index, random.below(3), random.chance(40));
        order.push_back(static_cast<int>(index));
    }
    if (p.edge == 3) {
        // A body one unit from the viewport's rear origin: the smallest
        // distance the oracle accepts. Zero gives 0/0, and the recompiler's
        // generated compares assert on not-a-number operands.
        for (unsigned view = 1; view <= 4; ++view) {
            const int body = read_half(rdram, 0x80901100u + view * 2);
            uint32_t raw;
            float cx, cz, fx, fz;
            raw = read_word(rdram, 0x80900600u + view * 4); std::memcpy(&cx, &raw, 4);
            raw = read_word(rdram, 0x80900800u + view * 4); std::memcpy(&cz, &raw, 4);
            raw = read_word(rdram, 0x80900d00u + view * 4); std::memcpy(&fx, &raw, 4);
            raw = read_word(rdram, 0x80900c00u + view * 4); std::memcpy(&fz, &raw, 4);
            place(static_cast<unsigned>(body), cx - fx * 1000.0f + 1.0f, 0.0f, cz - fz * 1000.0f);
        }
    }

    // Link the draw order, shuffled except for a leading root half the time.
    const size_t first = random.chance(50) ? 1 : 0;
    for (size_t i = order.size() - 1; i > first; --i) std::swap(order[i], order[first + random.below(static_cast<unsigned>(i - first + 1))]);
    for (size_t i = 0; i + 1 < order.size(); ++i)
        half(rdram, kObjects + static_cast<uint32_t>(order[i]) * 0x10cu + 0x06, order[i + 1]);
    return order.front();
}

bool compare_calls(const std::vector<Call>& expected, const std::vector<Call>& actual, int n, int step) {
    if (expected == actual) return true;
    std::cerr << "scene service mismatch case " << n << " step " << step
              << " ref=" << expected.size() << " guest=" << actual.size() << '\n';
    const size_t limit = std::min(expected.size(), actual.size());
    for (size_t i = 0; i < limit; ++i) {
        if (expected[i] != actual[i]) {
            std::cerr << "first differing call " << i << std::hex;
            std::cerr << "\n  ref  ";
            for (uint32_t v : expected[i]) std::cerr << ' ' << v;
            std::cerr << "\n  guest";
            for (uint32_t v : actual[i]) std::cerr << ' ' << v;
            std::cerr << std::dec << '\n';
            break;
        }
    }
    return false;
}

bool compare_ram(const std::vector<uint8_t>& expected, const std::vector<uint8_t>& actual, int n, int step) {
    if (std::memcmp(expected.data(), actual.data(), kScratchBegin) == 0 &&
        std::memcmp(expected.data() + kScratchEnd, actual.data() + kScratchEnd, expected.size() - kScratchEnd) == 0)
        return true;
    unsigned shown = 0;
    for (size_t i = 0; i < expected.size() && shown < 8; i += 4) {
        if (i >= kScratchBegin && i < kScratchEnd) continue;
        if (std::memcmp(expected.data() + i, actual.data() + i, 4) != 0) {
            uint32_t left{}, right{};
            std::memcpy(&left, expected.data() + i, 4);
            std::memcpy(&right, actual.data() + i, 4);
            std::cerr << "scene RAM mismatch case " << n << " step " << step << " at " << std::hex
                      << (0x80000000u + i) << " reference=" << left << " guest=" << right << std::dec << '\n';
            ++shown;
        }
    }
    return false;
}

recomp_context fresh_context() {
    recomp_context ctx{};
    ctx.r29 = address(kStack);
    ctx.r31 = address(0x80000000);
    return ctx;
}

void run(void (*body)(uint8_t*, recomp_context*), std::vector<uint8_t>& memory, int object) {
    recomp_context ctx = fresh_context();
    ctx.f_odd = &ctx.f0.u32h;
    ctx.r4 = static_cast<gpr>(object);
    calls.clear();
    widened_count = -1;
    body(memory.data(), &ctx);
}

struct Totals {
    unsigned fixtures = 0, builds = 0, commands = 0, drawn = 0, hidden = 0;
    std::array<unsigned, 34> seen{};
};

bool run_case(const std::vector<uint8_t>& base, const Params& p, Totals& totals) {
    auto initial = base;
    const int first = configure_case(initial, p);
    seams = p.seams;
    auto reference = initial;
    auto guest = initial;
    // The frame builder calls the body once per viewport on the same RAM.
    for (unsigned view = 1; view <= p.players; ++view) {
        for (auto* memory : {&reference, &guest}) {
            half(memory->data(), 0x800ce6a6, static_cast<int>(view));
            half(memory->data(), 0x800b6742, 0);
            half(memory->data(), 0x800986b8, static_cast<int>(view - 1));
            half(memory->data(), 0x800a2fba, static_cast<int>(view & 1));
        }
        const uint32_t cursor_before = read_word(reference.data(), kCursor);
        run(func_8000A6C0_reference, reference, first);
        const auto expected = calls;
        run(func_8000A6C0, guest, first);
        if (!compare_calls(expected, calls, static_cast<int>(totals.fixtures), static_cast<int>(view))) return false;
        if (!compare_ram(reference, guest, static_cast<int>(totals.fixtures), static_cast<int>(view))) return false;
        for (const Call& call : expected) ++totals.seen[call[0]];
        totals.commands += (read_word(reference.data(), kCursor) - cursor_before) / 8;
        totals.drawn += static_cast<unsigned>(read_half(reference.data(), 0x800b6742));
        ++totals.builds;
    }
    ++totals.fixtures;
    return true;
}

} // namespace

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

    // Stock first, then each enhancement alone, then all together.
    Seams stock, no_lod, imported, weather, everything;
    no_lod.no_lod = true;
    imported.imported = true;
    weather.weather = true;
    weather.tags = true;
    everything.no_lod = everything.imported = everything.weather = everything.tags = true;
    const Seams variants[] = {stock, no_lod, imported, weather, everything};

    Totals totals;
    uint32_t seed = 1;
    for (const Seams& variant : variants) {
        for (unsigned circuit = 0; circuit < 6; ++circuit) {
            for (unsigned players = 1; players <= 4; ++players) {
                for (unsigned cars : {6u, 16u}) {
                    for (unsigned reverse = 0; reverse < 2; ++reverse) {
                        for (unsigned edge = 0; edge < 4; ++edge) {
                            Params p{circuit, players, cars, reverse != 0, edge, variant, seed++};
                            if (!run_case(base, p, totals)) return 1;
                        }
                    }
                }
            }
        }
    }

    // Empty list: only the outer seam pair runs.
    {
        auto reference = base;
        auto guest = base;
        seams = stock;
        run(func_8000A6C0_reference, reference, -1);
        const auto expected = calls;
        run(func_8000A6C0, guest, -1);
        if (expected.size() != (kVanilla ? 0u : 2u) || !compare_calls(expected, calls, -1, 0) || !compare_ram(reference, guest, -1, 0)) {
            std::cerr << "scene empty-list mismatch\n";
            return 1;
        }
        ++totals.builds;
    }

    // Snapshot replay: restoring RAM after a build reproduces the next one.
    {
        Params p{4, 2, 16, false, 0, everything, 4242};
        auto memory = base;
        const int first = configure_case(memory, p);
        seams = p.seams;
        half(memory.data(), 0x800ce6a6, 1);
        run(func_8000A6C0, memory, first);
        const auto after_first = memory;
        half(memory.data(), 0x800ce6a6, 2);
        run(func_8000A6C0, memory, first);
        const auto expected_calls = calls;
        auto restored = after_first;
        half(restored.data(), 0x800ce6a6, 2);
        run(func_8000A6C0, restored, first);
        if (calls != expected_calls || !compare_ram(memory, restored, -2, 0)) {
            std::cerr << "scene snapshot replay mismatch\n";
            return 1;
        }
        totals.builds += 3;
    }

    // Every service and seam must have been reached by the oracle.
    for (unsigned id : {1u, 2u, 3u, 4u, 20u, 21u, 22u, 23u, 24u, 25u, 26u, 27u, 28u, 29u, 30u, 31u, 32u, 33u}) {
        if (kVanilla && id >= 20) break;    // host calls
        if (totals.seen[id] == 0) {
            std::cerr << "scene fixtures never reached call " << id << '\n';
            return 1;
        }
    }
    if (lamp_open || (lamp_spans == 0) != kVanilla) {
        std::cerr << "scene fixtures drew " << lamp_spans << " brake lamps\n";
        return 1;
    }
    std::cout << "Scene builder parity: " << totals.fixtures << " fixtures, " << totals.builds
              << " builds, " << totals.commands << " display-list commands, " << totals.drawn
              << " drawn segments; snapshot replay passed\n";
    return 0;
}
