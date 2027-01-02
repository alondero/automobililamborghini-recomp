// Complete USA race frame state machine parity against the independently
// generated ROM oracle. Service stubs record ordered calls with their
// arguments, the display-list cursor and a digest of the shared state at the
// call, then change state the way the real services can. The comparison covers
// persistent RAM, producer order and the command byte stream. This is a
// synchronous test: it does not cover the graphics or audio threads.
#include <algorithm>
#include <array>
#include <cmath>
#include <csetjmp>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <vector>

#include "recomp.h"
#include "guest_patch_data.inc"
#include "../guest/flow_seam.h"
#include "retail_course.h"

extern "C" void lambo_quick_restart(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }     // as the original

// The ticks of guest/native_ticks.c are off, as in the original; test_native_tick_rate.cpp turns them on.
extern "C" void lambo_physics_option(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }
extern "C" void run_race_tick(uint8_t*, recomp_context*) { std::cerr << "a tick in the original game\n"; std::exit(1); }
extern "C" void func_80014390(uint8_t*, recomp_context*) { std::cerr << "a tick looks for the ground in the original game\n"; std::exit(1); }
namespace lambo::ticks { void picture(uint8_t*) {} }
extern "C" void func_800030F8(uint8_t*, recomp_context*);
extern "C" void func_800030F8_reference(uint8_t*, recomp_context*);
extern "C" void lambo_flow_seam(uint8_t*, recomp_context*);

// The rear-view mirror's setting; the oracle has none.
static bool mirror_wanted = false;
static unsigned mirror_questions = 0;

namespace {
constexpr uint32_t kCursor = 0x800a39ccu;
constexpr uint32_t kRacers = 0x80902000u;
constexpr uint32_t kVehicles = 0x80910000u;
constexpr uint32_t kBodies = 0x80901100u;
constexpr uint32_t kTrack = 0x80340000u;
constexpr size_t kMemory = 0x924000;
// Compiler-owned stack scratch below the shared entry stack pointer.
constexpr size_t kStackLow = 0x7fe000;
constexpr size_t kStackHigh = 0x7ff020;
// Everything a frame may write. The rest of RAM is compared once per group.
constexpr std::pair<size_t, size_t> kDirty[] = {
    {0x098000, 0x09c000}, {0x0a2000, 0x0a7000}, {0x0b6000, 0x0b7000}, {0x0bb000, 0x0d0000},
    {0x900000, 0x903000}, {0x910000, 0x912000}};

// Id, arguments, digest of the shared state and display-list position.
using Call = std::array<uint32_t, 12>;
std::vector<Call> calls;
// Calls made for the rear-view mirror, kept apart so that the rest of the frame can be
// compared with the same frame without one.
std::vector<Call> mirror_calls;
bool in_mirror = false;
uint32_t mirror_start = 0, mirror_end = 0;
std::array<unsigned, 64> hits{};
uint64_t frame_seed = 0;
bool disturb = false;
bool force_sky = false;
float fov_add = 0.0f;
std::jmp_buf break_target;
bool break_expected = false;

gpr address(uint32_t a) { return static_cast<gpr>(static_cast<int32_t>(a)); }
int16_t& half(uint8_t* rdram, uint32_t a) { return MEM_H(0, address(a)); }
int32_t& word(uint8_t* rdram, uint32_t a) { return MEM_W(0, address(a)); }
int8_t& byte(uint8_t* rdram, uint32_t a) { return MEM_B(0, address(a)); }
uint32_t bits_of(float v) { uint32_t b; std::memcpy(&b, &v, 4); return b; }
float float_of(uint32_t b) { float v; std::memcpy(&v, &b, 4); return v; }
void floating(uint8_t* rdram, uint32_t a, float v) { word(rdram, a) = static_cast<int32_t>(bits_of(v)); }

struct Random {
    uint64_t state;
    uint32_t next() {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<uint32_t>(state >> 33);
    }
    int pick(std::initializer_list<int> values) { return *(values.begin() + next() % values.size()); }
    int range(int low, int high) { return low + static_cast<int>(next() % static_cast<uint32_t>(high - low + 1)); }
    float unit() { return static_cast<float>(range(-1000, 1000)) * 0.001f; }
    bool chance(unsigned percent) { return next() % 100u < percent; }
};

void emit(uint8_t* rdram, uint32_t w0, uint32_t w1) {
    const uint32_t at = static_cast<uint32_t>(word(rdram, kCursor));
    word(rdram, at) = static_cast<int32_t>(w0);
    word(rdram, at + 4) = static_cast<int32_t>(w1);
    word(rdram, kCursor) = static_cast<int32_t>(at + 8);
}

// Shared state another function can observe during a call.
uint32_t state_digest(uint8_t* rdram) {
    static constexpr std::pair<uint32_t, uint32_t> spans[] = {
        {0x098690, 0x098840}, {0x098c70, 0x098e00}, {0x0a2ba0, 0x0a2c00}, {0x0a2d00, 0x0a2d10},
        {0x0a2dbc, 0x0a2dc0}, {0x0a2fa0, 0x0a2fc0}, {0x0a39c0, 0x0a3a50}, {0x0b6740, 0x0b6744},
        {0x0bb078, 0x0bb07c}, {0x0ce6a0, 0x0ce820}, {0x900000, 0x900030}, {0x900100, 0x900130},
        {0x900200, 0x900230}, {0x902000, 0x9028c4}};
    uint32_t digest = 2166136261u;
    for (auto [low, high] : spans) {
        for (uint32_t at = low; at < high; at += 4) {
            uint32_t value;
            std::memcpy(&value, rdram + at, 4);
            digest = (digest ^ value) * 16777619u;
        }
    }
    return digest;
}

enum : unsigned { A0 = 1, A1 = 2, A2 = 4, A3 = 8, F12 = 16, F14 = 32, S10 = 64, S14 = 128, S18 = 256 };
Random service(int id, unsigned shape, uint8_t* rdram, recomp_context* ctx) {
    Call e{};
    e[0] = static_cast<uint32_t>(id);
    if (shape & A0) e[1] = static_cast<uint32_t>(ctx->r4);
    if (shape & A1) e[2] = static_cast<uint32_t>(ctx->r5);
    if (shape & A2) e[3] = static_cast<uint32_t>(ctx->r6);
    if (shape & A3) e[4] = static_cast<uint32_t>(ctx->r7);
    if (shape & F12) e[5] = ctx->f12.u32l;
    if (shape & F14) e[6] = ctx->f14.u32l;
    if (shape & S10) e[7] = static_cast<uint32_t>(MEM_W(0x10, ctx->r29));
    if (shape & S14) e[8] = static_cast<uint32_t>(MEM_W(0x14, ctx->r29));
    if (shape & S18) e[9] = static_cast<uint32_t>(MEM_W(0x18, ctx->r29));
    e[10] = state_digest(rdram);
    e[11] = static_cast<uint32_t>(word(rdram, kCursor));
    if (in_mirror) {
        mirror_calls.push_back(e);
        Random m{frame_seed * 977ull + mirror_calls.size()};
        m.next();
        return m;
    }
    calls.push_back(e);
    ++hits[static_cast<size_t>(id)];
    Random r{frame_seed * 0x9e3779b97f4a7c15ull + calls.size() * 1000003ull + static_cast<uint64_t>(id)};
    r.next();
    return r;
}

// Overwrite the shared scratch that every service may use, so the body must
// store and reload each value exactly where the original does.
void scratch(uint8_t* rdram, Random& r) {
    if (!disturb) return;
    for (uint32_t a : {0x8009869cu, 0x800986d8u, 0x800986e8u, 0x800986f8u})
        half(rdram, a) = static_cast<int16_t>(r.range(0, 16));
    half(rdram, 0x80098830) = static_cast<int16_t>(r.range(-300, 300));
    for (uint32_t a : {0x800ce788u, 0x800ce790u, 0x800ce798u, 0x800ce7a0u, 0x800ce7c0u, 0x800ce7c8u})
        floating(rdram, a, r.unit() * 8.0f);
}

void draw(int id, unsigned shape, uint8_t* rdram, recomp_context* ctx) {
    Random r = service(id, shape, rdram, ctx);
    scratch(rdram, r);
    for (int count = r.range(1, 3); count; --count) emit(rdram, 0xc0000000u | static_cast<uint32_t>(id), r.next());
}

void seam(uint8_t* rdram, int id) {
    recomp_context none{};
    Random r = service(32 + id, 0, rdram, &none);
    if (id != FLOW_SEAM_RACE_RESTART) emit(rdram, 0xe0000000u | static_cast<uint32_t>(id), r.next());
}

uint32_t field_of_view(uint8_t* rdram, uint32_t authored) {
    recomp_context view{};
    view.r4 = static_cast<gpr>(static_cast<int32_t>(authored));
    service(40, A0, rdram, &view);
    return bits_of(float_of(authored) + fov_add);
}

uint32_t sky(uint8_t* rdram, uint32_t authored) {
    recomp_context view{};
    view.r4 = authored;
    service(41, A0, rdram, &view);
    return force_sky ? 1u : authored;
}
} // namespace

extern "C" {
// Natives behind the production switch in src/lambo_game_flow.cpp.
void lambo_rt_probe_task_begin(uint8_t* rdram) { seam(rdram, FLOW_SEAM_TASK_BEGIN); }
void lambo_rain_frame(uint8_t* rdram) { recomp_context none{}; service(42, 0, rdram, &none); }
// The host's own effects write nothing to the frame that is built here.
void lambo_vfx_frame(uint8_t*) {}
extern "C++" void lambo_viewer_task_begin(uint8_t*) {}
void lambo_vfx_view(uint8_t*) {}
void lambo_vfx_restart(void) {}
void lambo_ws_split_wide_begin(uint8_t* rdram) { seam(rdram, FLOW_SEAM_SPLIT_WIDE_BEGIN); }
void lambo_sky_backdrop_begin(uint8_t* rdram) { seam(rdram, FLOW_SEAM_SKY_BEGIN); }
void lambo_sky_backdrop_end(uint8_t* rdram) { seam(rdram, FLOW_SEAM_SKY_END); }
void lambo_rain_camera(uint8_t* rdram) { seam(rdram, FLOW_SEAM_CAMERA_OVERLAY); }
void lambo_ws_quad_panel_bg_stretch(uint8_t* rdram) { seam(rdram, FLOW_SEAM_PANEL_BEGIN); }
void lambo_ws_quad_panel_bg_reset(uint8_t* rdram) { seam(rdram, FLOW_SEAM_PANEL_END); }
void lambo_field_restart(uint8_t* rdram) { seam(rdram, FLOW_SEAM_RACE_RESTART); }
unsigned int lambo_camera_fov_bits(unsigned int authored, uint8_t* rdram, int) { return field_of_view(rdram, authored); }
uint32_t lambo_sky_match_1p_guard(uint8_t* rdram, uint32_t authored) { return sky(rdram, authored); }

void lambo_mirror_shown(uint8_t* rdram, recomp_context* ctx) {
    ++mirror_questions;
    ctx->r2 = mirror_wanted;
    in_mirror = mirror_wanted;
    mirror_start = static_cast<uint32_t>(word(rdram, kCursor));
}
void lambo_mirror_frame(void) {}
void lambo_mirror_begin(uint8_t* rdram) { emit(rdram, 0xe0000000u | FLOW_SEAM_MIRROR_BEGIN, 0); }
void lambo_mirror_end(uint8_t* rdram) {
    emit(rdram, 0xe0000000u | FLOW_SEAM_MIRROR_END, 0);
    mirror_end = static_cast<uint32_t>(word(rdram, kCursor));
}
// Called by the mirror's own code only.
void func_80037780(uint8_t* rdram, recomp_context* ctx) { service(29, A0, rdram, ctx); }
void func_80076338(uint8_t* rdram, recomp_context* ctx) { service(30, A0, rdram, ctx); }

// Frozen oracle hooks, independent of the production switch.
void flow_reference_seam(uint8_t* rdram, int request) {
    static void (*const table[FLOW_SEAM_COUNT])(uint8_t*) = {
        lambo_rt_probe_task_begin, lambo_ws_split_wide_begin, lambo_sky_backdrop_begin,
        lambo_sky_backdrop_end, lambo_rain_camera, lambo_ws_quad_panel_bg_stretch,
        lambo_ws_quad_panel_bg_reset, lambo_field_restart};
    table[request](rdram);
    if (request == FLOW_SEAM_TASK_BEGIN) lambo_rain_frame(rdram);
}
uint32_t flow_reference_fov(uint8_t* rdram, uint32_t authored) { return field_of_view(rdram, authored); }
uint32_t flow_reference_sky(uint8_t* rdram, uint32_t authored) { return sky(rdram, authored); }

// The race exit helper stops audio and selects dispatcher state 5.
void func_80008E90(uint8_t* rdram, recomp_context* ctx) {
    service(1, 0, rdram, ctx);
    half(rdram, 0x800ce6ac) = 5;
}
void func_80008ECC(uint8_t* rdram, recomp_context* ctx) { service(2, 0, rdram, ctx); }
void func_80009158(uint8_t* rdram, recomp_context* ctx) {
    Random r = service(3, 0, rdram, ctx);
    scratch(rdram, r);
    if (disturb && r.chance(15)) {
        half(rdram, 0x800ce6b0) = static_cast<int16_t>(r.pick({3, 4, 5}));
        half(rdram, 0x800ce6b2) = static_cast<int16_t>(r.pick({0, 1, 2, 0x22, 90}));
    }
}
void func_8000A6C0(uint8_t* rdram, recomp_context* ctx) {
    draw(4, A0, rdram, ctx);
    const int16_t first = half(rdram, 0x800b6742), added = in_mirror ? 5 : 3;
    for (int16_t i = first; in_mirror && i >= 0 && i < 21; ++i) half(rdram, 0x800b6758u + i * 2u) = static_cast<int16_t>(700 + i);
    half(rdram, 0x800b6742) = static_cast<int16_t>(first + added);
}
void func_8000F068(uint8_t* rdram, recomp_context* ctx) { draw(5, A0, rdram, ctx); }
void func_800102D8(uint8_t* rdram, recomp_context* ctx) { draw(6, 0, rdram, ctx); }
void func_800152BC(uint8_t* rdram, recomp_context* ctx) {
    Random r = service(7, 0, rdram, ctx);
    scratch(rdram, r);
    if (disturb && r.chance(8)) half(rdram, 0x800ce808) = static_cast<int16_t>(r.pick({0, 1, 2, 3}));
}
void func_800165FC(uint8_t* rdram, recomp_context* ctx) { draw(8, 0, rdram, ctx); }
void func_80019D20(uint8_t* rdram, recomp_context* ctx) {
    Random r = service(9, A0, rdram, ctx);
    scratch(rdram, r);
    static const float distances[] = {49999.0f, 5000.0f, 4999.5f, 2500.25f, 100.0f, 0.0f};
    floating(rdram, 0x800a2bf0, distances[r.next() % 6u]);
    half(rdram, 0x800a2bec) = static_cast<int16_t>(r.pick({-1, 0, 1, 2, 5, 16}));
}
void func_800256C0(uint8_t* rdram, recomp_context* ctx) {
    Random r = service(10, 0, rdram, ctx);
    scratch(rdram, r);
}
void func_8002807C(uint8_t* rdram, recomp_context* ctx) {
    Random r = service(11, 0, rdram, ctx);
    scratch(rdram, r);
}
void func_80031960(uint8_t* rdram, recomp_context* ctx) {
    Random r = service(12, 0, rdram, ctx);
    scratch(rdram, r);
}
void func_80032450(uint8_t* rdram, recomp_context* ctx) {
    draw(13, 0, rdram, ctx);
    if (disturb) half(rdram, 0x800a2dbe) = static_cast<int16_t>(half(rdram, 0x800a2dbe) ^ 1);
}
void func_80036854(uint8_t* rdram, recomp_context* ctx) { draw(14, 0, rdram, ctx); }
void func_80050860(uint8_t* rdram, recomp_context* ctx) {
    in_mirror = false;      // the 2D layer comes next, with or without a mirror
    draw(15, 0, rdram, ctx);
}
void func_800657CC(uint8_t* rdram, recomp_context* ctx) {
    Random r = service(16, 0, rdram, ctx);
    scratch(rdram, r);
}
void func_80066F84(uint8_t* rdram, recomp_context* ctx) { service(17, A0 | A1 | A2 | A3 | S10, rdram, ctx); }
void func_800671F8(uint8_t* rdram, recomp_context* ctx) { service(18, A0 | A1 | A2 | A3 | S10, rdram, ctx); }
void func_80067328(uint8_t* rdram, recomp_context* ctx) { service(19, A0 | A1, rdram, ctx); }
void func_800673A0(uint8_t* rdram, recomp_context* ctx) { service(20, A0, rdram, ctx); }
void func_80067428(uint8_t* rdram, recomp_context* ctx) {
    Random r = service(21, A0, rdram, ctx);
    if (disturb) half(rdram, 0x80098830) = static_cast<int16_t>(r.range(0x3e, 0x41));
    ctx->r2 = r.next() & 1u;
}
void func_800676B4(uint8_t* rdram, recomp_context* ctx) { service(22, 0, rdram, ctx); }
void func_8006A8B4(uint8_t* rdram, recomp_context* ctx) { service(23, A0 | A1, rdram, ctx); }
void func_80071148(uint8_t* rdram, recomp_context* ctx) { draw(24, F12 | F14 | A2 | A3 | S10 | S14, rdram, ctx); }
void func_80075500(uint8_t* rdram, recomp_context* ctx) {
    Random r = service(25, A0 | A1 | A2 | A3 | S10 | S14 | S18, rdram, ctx);
    half(rdram, 0x800a2dbc) = static_cast<int16_t>(r.next());
    if (!in_mirror) return;
    // 1.5 across the view, as a fixed-point matrix stores it.
    MEM_H(0, ctx->r4) = 1;
    MEM_H(32, ctx->r4) = static_cast<int16_t>(0x8000);
}
void func_80075720(uint8_t* rdram, recomp_context* ctx) {
    Random r = service(26, F12, rdram, ctx);
    scratch(rdram, r);
    ctx->f0.fl = std::sqrt(ctx->f12.fl);
}
void func_80075730(uint8_t* rdram, recomp_context* ctx) {
    Random r = service(27, F12, rdram, ctx);
    scratch(rdram, r);
    ctx->f0.fl = r.unit();
}
void func_800758F0(uint8_t* rdram, recomp_context* ctx) {
    Random r = service(28, F12, rdram, ctx);
    scratch(rdram, r);
    ctx->f0.fl = r.unit();
}

void do_break(uint32_t vram) {
    if (break_expected) std::longjmp(break_target, 1);
    std::cerr << "Unexpected break at " << std::hex << vram << '\n';
    std::abort();
}
void switch_error(const char* name, uint32_t a, uint32_t v) {
    std::cerr << name << " invalid switch " << std::hex << a << ' ' << v << '\n';
    std::abort();
}
recomp_func_t* get_function(int32_t vram) {
    std::cerr << "Unexpected get_function " << std::hex << static_cast<uint32_t>(vram) << '\n';
    std::abort();
}
} // extern "C"

namespace {
std::vector<uint8_t> make_base(const std::vector<uint8_t>& rom) {
    std::vector<uint8_t> memory(kMemory, 0);
    auto* rdram = memory.data();
    // Linear main-image data supplies the constants at 0x8008D690..0x8008D708.
    for (size_t off = 0x80c00; off < 0x90c00; ++off)
        byte(rdram, 0x80080000u + static_cast<uint32_t>(off - 0x80c00)) = static_cast<int8_t>(rom[off]);
    for (size_t i = 0; i < sizeof(guest_patch_data); ++i)
        byte(rdram, 0x80801000u + static_cast<uint32_t>(i)) = static_cast<int8_t>(guest_patch_data[i]);
    Random r{0xba5eull};
    for (uint32_t a = kTrack; a < kTrack + 0x400; a += 4) word(rdram, a) = static_cast<int32_t>(r.next());
    for (uint32_t a = 0x801e9ea0; a < 0x801ea3a0; a += 4) floating(rdram, a, static_cast<float>(r.range(-9000, 9000)) * 0.25f);
    for (uint32_t a = 0x8013e600; a < 0x8013e680; a += 2) half(rdram, a) = static_cast<int16_t>(r.range(200, 3500));
    for (uint32_t a = 0x8011f0e0; a < 0x8011f100; a += 4) word(rdram, a) = static_cast<int32_t>(0x8011f000u + (r.next() & 0xff8u));
    return memory;
}

struct Fixture {
    uint64_t seed = 1;
    int phase = 3;
    int mode = 2;
    int players = 1;
    int pause = 0;
    int cursor = 0;
    int buttons = 0;
    int fade_step = 0;
    int fade = 0xff;
    int field = 6;
    int timer = 60;
    int round = 1;
    int circuit = 0;
    int layout = 0;
    int reversed = 0;
};

void configure(uint8_t* rdram, const Fixture& f) {
    Random r{f.seed * 0x9e3779b97f4a7c15ull + 0x7654321ull};
    r.next();
    half(rdram, 0x8008c184) = static_cast<int16_t>(f.seed & 1u);
    half(rdram, 0x800ce6a4) = static_cast<int16_t>(f.players);
    half(rdram, 0x800ce6ac) = 8;
    half(rdram, 0x800ce6b0) = static_cast<int16_t>(f.phase);
    half(rdram, 0x800ce6b2) = static_cast<int16_t>(f.timer);
    half(rdram, 0x800ce6b4) = static_cast<int16_t>(f.mode);
    half(rdram, 0x800ce6b6) = static_cast<int16_t>(r.range(0, 4));
    half(rdram, 0x800ce6ba) = static_cast<int16_t>(f.round);
    half(rdram, 0x800ce780) = static_cast<int16_t>(r.pick({0, 0, 1, 500, -1}));
    half(rdram, 0x800ce794) = static_cast<int16_t>(f.circuit);
    half(rdram, 0x800ce7a8) = static_cast<int16_t>(f.reversed);
    half(rdram, 0x800ce7ac) = static_cast<int16_t>(f.field);
    half(rdram, 0x800ce7bc) = static_cast<int16_t>(f.layout);
    half(rdram, 0x800ce808) = static_cast<int16_t>(f.pause);
    half(rdram, 0x800ce810) = static_cast<int16_t>(f.cursor);
    half(rdram, 0x800a2d04) = static_cast<int16_t>(f.fade_step);
    half(rdram, 0x800a2d06) = static_cast<int16_t>(r.range(-5, 5));
    half(rdram, 0x800a2d08) = static_cast<int16_t>(f.fade);
    half(rdram, 0x800a2bf4) = static_cast<int16_t>(r.pick({0, 0, 1, 2, 8, -1, -8}));
    half(rdram, 0x800a39da) = static_cast<int16_t>(r.range(0, 3));
    word(rdram, 0x800a39dc) = static_cast<int32_t>(0x800a39e0u);
    for (uint32_t a = 0x800a39e0; a < 0x800a39f8; ++a)
        byte(rdram, a) = static_cast<int8_t>(r.pick({0, 0, 3, 4, -3, -4, 60, 61, 64, 65, -60, -61, -64, -65, 127, -128}));
    for (uint32_t i = 0; i < 4; ++i) {
        const bool pressed = i == static_cast<uint32_t>(half(rdram, 0x800a39da)) || r.chance(25);
        half(rdram, 0x800a3a00 + i * 2) = static_cast<int16_t>((pressed ? f.buttons : 0) | r.pick({0, 0, 0x0020, 0x0800}));
        half(rdram, 0x800a39f8 + i * 2) = static_cast<int16_t>(r.pick({0, 1, 0x1000}));
        half(rdram, 0x800a3a08 + i * 2) = static_cast<int16_t>(r.pick({0, 1, 9}));
        word(rdram, 0x800a3a30 + i * 4) = r.pick({0, 0, 1, 7, -1});
        word(rdram, 0x800a3a40 + i * 4) = r.pick({0, 1, 3, 5});
    }
    half(rdram, 0x800a39c0) = static_cast<int16_t>(r.range(900, 990));
    half(rdram, 0x800a39c2) = static_cast<int16_t>(r.pick({991, 1000, 1010, 800, 32767}));
    for (uint32_t a = 0x800a39c4; a < 0x800a39c7; ++a) byte(rdram, a) = static_cast<int8_t>(r.next());
    word(rdram, 0x800a39c8) = static_cast<int32_t>(0x80200000u + (r.next() & 0xffff8u));
    word(rdram, 0x800c6c20) = static_cast<int32_t>(0x80210000u + (r.next() & 0xfff8u));
    word(rdram, 0x800c6c20 + 0x7a50) = static_cast<int32_t>(0x80220000u + (r.next() & 0xfff8u));
    word(rdram, 0x80098238) = static_cast<int32_t>(kTrack);
    half(rdram, 0x800a5ee0) = static_cast<int16_t>(r.range(1, 60));
    half(rdram, 0x800a5ee2) = static_cast<int16_t>(r.range(1, 60));
    half(rdram, 0x8009b19c) = static_cast<int16_t>(r.range(-3, 3));
    half(rdram, 0x8009b1ac) = static_cast<int16_t>(r.range(-3, 3));
    for (uint32_t a : {0x8009869cu, 0x800986d8u, 0x800986e8u, 0x800986f8u, 0x80098736u})
        half(rdram, a) = static_cast<int16_t>(r.range(0, 16));
    half(rdram, 0x80098830) = static_cast<int16_t>(r.range(-300, 300));
    for (uint32_t a : {0x800ce788u, 0x800ce790u, 0x800ce798u, 0x800ce7a0u, 0x800ce7c0u, 0x800ce7c8u})
        floating(rdram, a, r.unit());
    for (uint32_t a = 0x80098c78; a < 0x80098f00; a += 2) half(rdram, a) = static_cast<int16_t>(r.range(0, 99));
    for (uint32_t i = 0; i < 8; ++i) {
        half(rdram, 0x80900000 + i * 2) = static_cast<int16_t>(r.range(0, 3));
        half(rdram, 0x80900100 + i * 2) = static_cast<int16_t>(r.pick({200, 230, 900, 3480, 3500, -100}));
        half(rdram, 0x80900200 + i * 2) = static_cast<int16_t>(r.pick({0, 5, 352, 359, 360, -9}));
        floating(rdram, 0x80900600 + i * 4, r.unit() * 4000.0f);
        floating(rdram, 0x80900800 + i * 4, r.unit() * 4000.0f);
        floating(rdram, 0x80900c00 + i * 4, r.unit());
        floating(rdram, 0x80900d00 + i * 4, r.unit());
    }
    const bool coincident = r.chance(5);
    const int shift = r.range(0, 16);
    const int turn = r.range(0, 16);
    const bool frozen = r.chance(50);
    for (int i = 0; i < 17; ++i) {
        const uint32_t racer = kRacers + static_cast<uint32_t>(i) * 0x84u;
        const int body = (i + shift) % 17;
        const uint32_t vehicle = kVehicles + static_cast<uint32_t>(body) * 0x10cu;
        const int rank = i >= 1 && i <= f.field ? 1 + (i - 1 + turn) % f.field : 0;
        half(rdram, kBodies + static_cast<uint32_t>(i) * 2) = static_cast<int16_t>(body);
        half(rdram, racer) = static_cast<int16_t>(r.pick({1, 1, 1, 1, 0, 2}));
        half(rdram, racer + 0x04) = static_cast<int16_t>(rank);
        half(rdram, racer + 0x06) = static_cast<int16_t>(frozen && rank <= f.field / 2 ? rank : r.pick({-1, 0}));
        half(rdram, racer + 0x0a) = static_cast<int16_t>(r.range(0, 12));
        floating(rdram, racer + 0x1c, r.chance(12) ? -1.0f : static_cast<float>(r.range(0, 396)) * 0.25f);
        half(rdram, racer + 0x28) = static_cast<int16_t>(r.range(-300, 300));
        half(rdram, racer + 0x50) = static_cast<int16_t>(r.pick({0, 0, 1, 2, -1}));
        floating(rdram, racer + 0x60, static_cast<float>(r.range(0, 100)) * 0.01f);
        half(rdram, vehicle + 0x0e) = static_cast<int16_t>(i >= 1 && i <= f.players ? i : 5 + i % 4);
        floating(rdram, vehicle + 0x14, coincident ? 0.0f : r.unit() * 4000.0f);
        floating(rdram, vehicle + 0x1c, coincident ? 0.0f : r.unit() * 4000.0f);
    }
    if (coincident) {
        floating(rdram, 0x80900604, 0.0f);
        floating(rdram, 0x80900804, 0.0f);
    }
}

bool compare_calls(const std::vector<Call>& expected, const std::vector<Call>& actual) {
    if (expected == actual) return true;
    std::cerr << "Game-flow call mismatch: reference=" << expected.size() << " guest=" << actual.size() << '\n';
    const size_t limit = std::min(expected.size(), actual.size());
    for (size_t i = 0; i < limit; ++i) {
        if (expected[i] == actual[i]) continue;
        std::cerr << "first differing call " << i << std::hex << "\n  reference:";
        for (uint32_t v : expected[i]) std::cerr << ' ' << v;
        std::cerr << "\n  guest:    ";
        for (uint32_t v : actual[i]) std::cerr << ' ' << v;
        if (i) std::cerr << "\n  previous call id " << expected[i - 1][0];
        std::cerr << std::dec << '\n';
        return false;
    }
    if (limit) std::cerr << "last shared call id " << expected[limit - 1][0] << '\n';
    return false;
}

bool compare_span(const uint8_t* expected, const uint8_t* actual, size_t low, size_t high) {
    if (std::memcmp(expected + low, actual + low, high - low) == 0) return true;
    for (size_t i = low; i < high; i += 4) {
        uint32_t left{}, right{};
        std::memcpy(&left, expected + i, 4);
        std::memcpy(&right, actual + i, 4);
        if (left == right) continue;
        std::cerr << "Game-flow RAM mismatch at " << std::hex << (0x80000000u + i) << " reference=" << left
                  << " guest=" << right << std::dec << '\n';
        return false;
    }
    return false;
}

bool compare_all(const std::vector<uint8_t>& expected, const std::vector<uint8_t>& actual) {
    return compare_span(expected.data(), actual.data(), 0, kStackLow) &&
        compare_span(expected.data(), actual.data(), kStackHigh & ~size_t(3), kMemory);
}

recomp_context fresh_context() {
    recomp_context ctx{};
    ctx.r29 = address(0x807ff000);
    ctx.r31 = address(0x80000000);
    return ctx;
}

struct Harness {
    std::vector<uint8_t> base, reference, guest;
    unsigned fixtures = 0;
    unsigned updates = 0;
    unsigned commands = 0;

    void load(const Fixture& f) {
        for (auto [low, high] : kDirty) {
            std::memcpy(reference.data() + low, base.data() + low, high - low);
        }
        configure(reference.data(), f);
        std::memcpy(guest.data() + 0x8c000, reference.data() + 0x8c000, 0x1000);
        for (auto [low, high] : kDirty) {
            std::memcpy(guest.data() + low, reference.data() + low, high - low);
        }
    }

    // One frame of both bodies from identical state.
    bool step(uint64_t seed) {
        frame_seed = seed;
        recomp_context reference_ctx = fresh_context();
        recomp_context guest_ctx = fresh_context();
        reference_ctx.f_odd = &reference_ctx.f0.u32h;
        guest_ctx.f_odd = &guest_ctx.f0.u32h;
        calls.clear();
        func_800030F8_reference(reference.data(), &reference_ctx);
        const auto expected = calls;
        calls.clear();
        func_800030F8(guest.data(), &guest_ctx);
        if (!compare_calls(expected, calls)) return false;
        for (auto [low, high] : kDirty) {
            if (!compare_span(reference.data(), guest.data(), low, high)) return false;
        }
        if (static_cast<uint32_t>(guest_ctx.r29) != 0x807ff000u) {
            std::cerr << "Guest stack pointer was not restored\n";
            return false;
        }
        const uint32_t start = static_cast<uint32_t>(word(guest.data(), 0x800a2bfc)) + 0x1c0u;
        commands += (static_cast<uint32_t>(word(guest.data(), kCursor)) - start) / 8u;
        ++updates;
        return true;
    }

    bool run(const Fixture& f, int steps) {
        load(f);
        for (int i = 0; i < steps; ++i) {
            if (!step(f.seed * 16u + static_cast<uint64_t>(i))) {
                std::cerr << "fixture " << fixtures << " step " << i << " seed=" << f.seed << " phase=" << f.phase
                          << " mode=" << f.mode << " players=" << f.players << " pause=" << f.pause
                          << " cursor=" << f.cursor << " buttons=" << f.buttons << " field=" << f.field << '\n';
                return false;
            }
            // The next frame uses the other task slot.
            for (auto* rdram : {reference.data(), guest.data()}) half(rdram, 0x8008c184) ^= 1;
        }
        ++fixtures;
        return true;
    }

    // Apply one input or timing change to both bodies.
    void set(uint32_t a, int value) {
        for (auto* rdram : {reference.data(), guest.data()}) half(rdram, a) = static_cast<int16_t>(value);
    }
    int get(uint32_t a) { return half(guest.data(), a); }
};

constexpr uint32_t kState = 0x800ce6ac, kPhase = 0x800ce6b0, kTimer = 0x800ce6b2, kRound = 0x800ce6ba,
    kCircuit = 0x800ce794, kPause = 0x800ce808, kMenu = 0x800ce810, kFade = 0x800a2d08, kFadeStep = 0x800a2d04,
    kPads = 0x800a3a00, kPlayers = 0x800ce6a4, kLayout = 0x800ce7bc;

// Scripted multi-frame sequences. Parity is checked every frame, and each
// sequence also asserts the outcome that the state model documents.
struct Script {
    Harness& h;
    const char* name;
    uint64_t seed;
    bool ok = true;

    void frame() { ok = ok && h.step(seed++); }
    void press(int port, int buttons) {
        h.set(kPads + static_cast<uint32_t>(port) * 2, buttons);
        frame();
        h.set(kPads + static_cast<uint32_t>(port) * 2, 0);
    }
    // The presentation owner advances the transition between frames.
    void finish_fade() {
        expect(kFade, 0xff);
        expect(kFadeStep, -0x10);
        h.set(kFade, 0);
        frame();
    }
    void expect(uint32_t a, int value) {
        if (!ok || h.get(a) == value) return;
        std::cerr << name << ": expected " << value << " at " << std::hex << a << std::dec
                  << ", got " << h.get(a) << '\n';
        ok = false;
    }
    void expect_calls(int id, int count) {
#ifdef LAMBO_GUEST_VANILLA
        if (id > 28) return;    // host requests and queries
#endif
        const auto seen = std::count_if(calls.begin(), calls.end(),
            [id](const Call& c) { return c[0] == static_cast<uint32_t>(id); });
        if (!ok || seen == count) return;
        std::cerr << name << ": expected " << count << " calls of " << id << ", got " << seen << '\n';
        ok = false;
    }
};

bool sequences(Harness& h, unsigned& count) {
    uint64_t seed = 900000;
    auto play = [&](const char* name, Fixture f, const std::function<void(Script&)>& body) {
        f.seed = ++seed * 2;
        h.load(f);
        for (uint32_t i = 0; i < 4; ++i) h.set(kPads + i * 2, 0);
        // A running race ranks every entrant from its own progress.
        for (int i = 1; i <= f.field; ++i) {
            const uint32_t racer = kRacers + static_cast<uint32_t>(i) * 0x84u;
            h.set(racer, 1);
            for (auto* rdram : {h.reference.data(), h.guest.data()})
                floating(rdram, racer + 0x1c, static_cast<float>((i * 7) % 17) + 0.5f);
        }
        Script s{h, name, seed * 64u};
        body(s);
        ++count;
        if (!s.ok) std::cerr << "sequence failed: " << name << '\n';
        return s.ok;
    };
    auto fixture = [](int phase, int mode, int players) {
        Fixture f;
        f.phase = phase;
        f.mode = mode;
        f.players = players;
        return f;
    };
    bool ok = true;

    for (int players : {0, 1}) {
        ok = ok && play("attract timeout returns to the title", fixture(3, 4, players), [&](Script& s) {
            h.set(0x800ce780, 1);
            s.frame();
            s.expect(kFade, 0xff);
            s.expect(kFadeStep, 0);
            s.frame();
            s.finish_fade();
            s.expect(kState, 5);
        });
    }
    ok = ok && play("START ends the attract race", fixture(3, 4, 1), [&](Script& s) {
        s.press(0, 0x1000);
        s.expect(kState, 5);
        s.expect(kPause, 0);
    });
    ok = ok && play("countdown becomes driving", fixture(2, 1, 1), [&](Script& s) {
        s.frame();
        s.expect(kState, 8);
        h.set(kPhase, 3);
        s.frame();
        s.expect(kState, 8);
        s.expect(kPhase, 3);
    });
    for (int players = 1; players <= 4; ++players) {
        for (int mode = 0; mode <= 3; ++mode) {
            ok = ok && play("pause and continue", fixture(3, mode, players), [&](Script& s) {
                s.press(players - 1, 0x1000);
                s.expect(kPause, 1);
                s.expect(0x800a39da, players - 1);
                s.expect(kPads + static_cast<uint32_t>(players - 1) * 2, 0);
                s.expect_calls(9, 2);
                s.frame();
                s.expect_calls(9, 0); // the race is not updated while paused
                s.expect_calls(11, 1);
                s.press(players - 1, 0x8000);
                s.expect(kPause, 0);
                s.frame();
                s.expect_calls(9, 2);
            });
            ok = ok && play("pause and restart", fixture(3, mode, players), [&](Script& s) {
                s.press(0, 0x1000);
                h.set(kMenu, 1);
                s.press(0, 0x8000);
                s.expect(kState, 7);
                s.expect(kRound, 0);
                s.expect_calls(32 + FLOW_SEAM_RACE_RESTART, 1);
            });
            ok = ok && play("pause and leave", fixture(3, mode, players), [&](Script& s) {
                s.press(0, 0x1000);
                h.set(kMenu, 6);
                s.press(0, 0x8000);
                s.expect(kPhase, 1);
                s.expect(kPause, 0);
                s.expect(kState, 8);
                s.finish_fade();
                s.expect(kState, 5);
            });
            Fixture retire = fixture(3, mode, players);
            retire.field = mode == 2 ? 16 : 6;
            ok = ok && play("pause and retire", retire, [&](Script& s) {
                s.press(0, 0x1000);
                h.set(kMenu, 2);
                s.press(0, 0x8000);
                s.expect(kState, players < 3 ? 9 : 0xf);
                if (players >= 3) return;
                // Every player is placed behind every computer car.
                for (int i = 1; i <= players; ++i) {
                    const int place = h.get(kRacers + static_cast<uint32_t>(i) * 0x84u + 6);
                    if (place > retire.field - players && place <= retire.field) continue;
                    std::cerr << "player " << i << " retired in place " << place << '\n';
                    s.ok = false;
                }
            });
        }
    }
    ok = ok && play("split direction toggles", fixture(3, 2, 2), [&](Script& s) {
        s.press(0, 0x1000);
        h.set(kMenu, 4);
        s.press(0, 0x8000);
        s.expect(kLayout, 1);
        s.press(0, 0x8000);
        s.expect(kLayout, 0);
    });
    ok = ok && play("view adjustment", fixture(3, 2, 2), [&](Script& s) {
        s.press(0, 0x1000);
        h.set(kMenu, 3);
        s.press(0, 0x8000);
        s.expect(kPause, 2);
        for (int i = 0; i < 40; ++i) s.frame();
        s.expect(kPause, 2);
        s.press(0, 0x8000);
        s.expect(kPause, 1);
    });
    ok = ok && play("arcade advances to the next circuit", fixture(5, 1, 1), [&](Script& s) {
        h.set(kTimer, 1);
        s.frame();
        s.finish_fade();
        s.expect(kState, 7);
        s.expect(kRound, 2);
        s.expect(kCircuit, 1);
    });
    ok = ok && play("arcade ends after the third race", fixture(5, 1, 1), [&](Script& s) {
        h.set(kRound, 2);
        h.set(kTimer, 1);
        s.frame();
        s.finish_fade();
        s.expect(kState, 0xb);
        s.expect(kCircuit, 0);
    });
    ok = ok && play("single race shows results", fixture(5, 2, 3), [&](Script& s) {
        h.set(kTimer, 1);
        s.frame();
        s.finish_fade();
        s.expect(kState, 9);
    });
    for (int limit : {0, 1}) {
        ok = ok && play("championship continues or ends", fixture(5, 3, 1), [&](Script& s) {
            h.set(0x800ce6b6, limit);
            h.set(kFade, 0);
            s.frame();
            s.expect(kState, limit >= 1 ? 9 : 5);
        });
    }
    ok = ok && play("START skips the finish display", fixture(5, 2, 1), [&](Script& s) {
        s.press(0, 0x1000);
        s.expect(kPause, 0);
        s.finish_fade();
        s.expect(kState, 9);
    });
    ok = ok && play("phase 4 timer returns to the title", fixture(4, 0, 1), [&](Script& s) {
        h.set(kTimer, 0x23);
        s.frame();
        s.expect(kFadeStep, 0);
        s.frame();
        s.expect(kFadeStep, -0x10);
        for (int i = 0; i < 0x21; ++i) s.frame();
        s.expect(kState, 8);
        s.frame();
        s.expect(kState, 5);
    });
    ok = ok && play("pause state 3 leaves one view without players", fixture(3, 2, 2), [&](Script& s) {
        h.set(kPause, 3);
        s.frame();
        s.expect(kPlayers, 0);
        s.expect_calls(13, 1);
    });
    return ok;
}

// A zero fog range must stop at the divide guard with the task half built. The
// machine-translated original cannot run this case: its host division faults
// before its own guard. The oracle's frame with a valid range supplies the
// rest: the guest must have made the same calls and written the same commands
// as that frame up to the fog command, and nothing after it.
bool divide_guard(Harness& h) {
    constexpr uint32_t kFogCommand = 0xbc000008u;
    constexpr int kPoison = 0x5a5a5a5a;
    Fixture f;
    f.seed = 5150;
    f.players = 4;
    h.load(f);
    if (!h.step(5150)) return false;
    const auto complete = calls;
    auto frame = h.reference;    // loading a fixture clears the display list
    const uint32_t start = static_cast<uint32_t>(word(frame.data(), 0x800a2bfc)) + 0x1c0u;
    const uint32_t end = static_cast<uint32_t>(word(frame.data(), kCursor));
    uint32_t command = start;
    while (command < end && static_cast<uint32_t>(word(frame.data(), command)) != kFogCommand) command += 8;
    const auto prefix = static_cast<size_t>(std::count_if(complete.begin(), complete.end(),
        [&](const Call& c) { return c[11] <= command; }));
    if (command == end || prefix == 0 || prefix == complete.size()) {
        std::cerr << "The frame with a valid fog range has no fog command between its calls\n";
        return false;
    }

    h.load(f);
    h.set(0x800a39c2, h.get(0x800a39c0));
    for (uint32_t at = start; at < end; at += 4) word(h.guest.data(), at) = kPoison;
    frame_seed = 5150;
    calls.clear();
    recomp_context ctx = fresh_context();
    ctx.f_odd = &ctx.f0.u32h;
    break_expected = true;
    volatile bool stopped = false;
    if (setjmp(break_target) == 0) func_800030F8(h.guest.data(), &ctx);
    else stopped = true;
    break_expected = false;

    bool same = stopped && calls.size() == prefix &&
        static_cast<uint32_t>(word(h.guest.data(), kCursor)) == command + 8;
    // The state digest differs, because it covers the fog range itself.
    for (size_t i = 0; same && i < prefix; ++i)
        same = std::equal(calls[i].begin(), calls[i].begin() + 10, complete[i].begin()) && calls[i][11] == complete[i][11];
    for (uint32_t at = start; same && at <= command; at += 4)
        same = word(h.guest.data(), at) == word(frame.data(), at);
    for (uint32_t at = command + 4; same && at < end; at += 4) same = word(h.guest.data(), at) == kPoison;
    if (!same) std::cerr << "Zero fog range did not stop at the divide guard\n";
    h.load(f);
    return same;
}

// Restoring RAM between frames, as a save state does, must reproduce the next
// frame exactly: the body keeps no state outside guest memory.
bool snapshot_replay(Harness& h) {
    for (int pause = 0; pause <= 2; ++pause) {
        Fixture f;
        f.seed = 7000 + static_cast<uint64_t>(pause);
        f.players = 1 + pause;
        f.pause = pause;
        if (!h.run(f, 1)) return false;
        const auto snapshot = h.guest;
        if (!h.step(1)) return false;
        const auto expected_calls = calls;
        const auto expected = h.guest;
        if (!h.step(2) || !h.step(3)) return false;
        h.guest = snapshot;
        h.reference = snapshot;
        if (!h.step(1) || calls != expected_calls || !compare_all(expected, h.guest)) {
            std::cerr << "Game-flow snapshot replay mismatch\n";
            return false;
        }
    }
    return true;
}

#ifndef LAMBO_GUEST_VANILLA
// The same frames with and without the rear-view mirror. The mirror may add one block of
// commands before the 2D layer and use the drawing scratch listed here. Everything else,
// and every other call with its arguments, must be the same: it cannot change a race.
bool mirror_changes_no_race(Harness& h, unsigned& drawn_frames, unsigned& refused) {
    constexpr std::pair<uint32_t, uint32_t> kScratch[] = {
        {0x8009884c, 0x80098850}, {0x80098890, 0x80098894}, {0x800988d8, 0x800988dc}, // point being turned
        {0x800a2f28, 0x800a2f2a},                       // segment of view 0
        {0x80900100, 0x80900102},                       // camera of view 0: distance, place, direction
        {0x80900600, 0x80900604}, {0x80900700, 0x80900704}, {0x80900800, 0x80900804},
        {0x80900c00, 0x80900c04}, {0x80900d00, 0x80900d04},
        // Overwritten here by the stand-ins of the drawing services, as by the real ones.
        {0x8009869c, 0x8009869e}, {0x800986d8, 0x800986da}, {0x800986e8, 0x800986ea}, {0x800986f8, 0x800986fa},
        {0x80098830, 0x80098832},
        {kCursor, kCursor + 4}};
    const auto frame = [&](std::vector<uint8_t>& memory, bool wanted, uint64_t seed) {
        mirror_wanted = wanted;
        in_mirror = false;
        frame_seed = seed;
        calls.clear();
        mirror_calls.clear();
        mirror_start = mirror_end = 0;
        recomp_context ctx = fresh_context();
        ctx.f_odd = &ctx.f0.u32h;
        func_800030F8(memory.data(), &ctx);
        mirror_wanted = false;
        return calls;
    };
    const auto fail = [&](const char* what, uint64_t seed) {
        std::cerr << "Mirror: " << what << " (seed " << seed << ")\n";
        return false;
    };
    for (uint64_t seed = 1; seed <= 1000; ++seed) {
        Random r{seed * 31};
        r.next();
        Fixture f;
        f.seed = seed;
        f.phase = r.pick({2, 3, 3, 3, 3, 5});
        f.mode = r.pick({0, 1, 2, 3, 4});
        f.players = r.pick({1, 1, 1, 1, 1, 1, 1, 1, 2, 3, 4});
        f.pause = r.pick({0, 0, 0, 1});
        f.field = r.pick({6, 16});
        h.load(f);
        auto* rdram = h.guest.data();
        half(rdram, 0x80900102) = static_cast<int16_t>(r.pick({0, 0, 0, 100, 100, 101, 200}));   // distance of the camera
        half(rdram, kRacers + 0x84 + 2) = static_cast<int16_t>(r.pick({0, 0, 0, 0, 0, 0, 0, 1, 2, 3}));      // running, or not
        half(rdram, kRacers + 0x84 + 0x50) = static_cast<int16_t>(r.pick({0, 0, 0, 0, 0, 0, 0, 1}));
        half(rdram, 0x800a39e0) = static_cast<int16_t>(r.pick({0, 0, 0, 0, 0x0008, 0x0002}));    // looking back
        // The table of road sectors, which the mirror's view needs.
        word(rdram, 0x800bf1c4) = static_cast<int32_t>(kTrack);
        auto plain = h.guest, mirrored = h.guest;
        const auto expected = frame(plain, false, seed);
        if (!mirror_calls.empty()) return fail("off made a call of its own", seed);
        const auto actual = frame(mirrored, true, seed);
        const auto extra = static_cast<uint32_t>(word(mirrored.data(), kCursor)) - static_cast<uint32_t>(word(plain.data(), kCursor));
        const bool drawn = mirror_end != 0;
        const bool inside = half(h.guest.data(), 0x80900102) < 101 && half(h.guest.data(), kRacers + 0x84 + 2) == 0 &&
            half(h.guest.data(), kRacers + 0x84 + 0x50) == 0 && half(h.guest.data(), 0x800a39e0) == 0;
        if (drawn && (f.players != 1 || f.mode == 4 || !inside)) return fail("drawn where it must not be", seed);
        if (extra != (drawn ? mirror_end - mirror_start : 0)) return fail("commands outside its block", seed);
        ++(drawn ? drawn_frames : refused);
        // The calls after the mirror are the same, only further on in the list.
        if (expected.size() != actual.size()) return fail("changed the other calls", seed);
        for (size_t i = 0; i < expected.size(); ++i) {
            const bool after = expected[i][11] > mirror_start || (expected[i][11] == mirror_start && actual[i][11] != mirror_start);
            if (!std::equal(expected[i].begin(), expected[i].begin() + 10, actual[i].begin()) ||
                actual[i][11] != expected[i][11] + (drawn && after ? extra : 0)) return fail("changed another call", seed);
        }
        if (drawn) {
            // Its projection turns left and right around: -1.5 across.
            const uint32_t projection = static_cast<uint32_t>(word(mirrored.data(), 0x800a2bfc)) + 64;
            if (half(mirrored.data(), projection) != -2 || half(mirrored.data(), projection + 32) != static_cast<int16_t>(0x8000))
                return fail("not reversed", seed);
            for (uint32_t i : {0u, 32u}) half(mirrored.data(), projection + i) = half(plain.data(), projection + i);
            // Take its block out of the list; the rest must be the plain frame's commands.
            const auto at = [](uint32_t a) { return static_cast<size_t>(a - 0x80000000u); };
            const uint32_t end = static_cast<uint32_t>(word(mirrored.data(), kCursor));
            const size_t rest = end - mirror_end;
            std::memmove(mirrored.data() + at(mirror_start), mirrored.data() + at(mirror_end), rest);
            std::memcpy(mirrored.data() + at(mirror_start) + rest, plain.data() + at(mirror_start) + rest, mirror_end - mirror_start);
        }
        for (size_t i = 0; i < kStackLow || i < kMemory; i += 2) {
            if (i == kStackLow) i = kStackHigh & ~size_t(3);
            if (std::memcmp(plain.data() + i, mirrored.data() + i, 2) == 0) continue;
            const uint32_t where = 0x80000000u + static_cast<uint32_t>(i ^ 2);
            bool scratch_value = false;
            for (auto [low, high] : kScratch) scratch_value |= drawn && where >= low && where < high;
            if (scratch_value) continue;
            std::cerr << "at " << std::hex << where << std::dec << '\n';
            return fail("changed a value of the game", seed);
        }
    }
    return true;
}
#endif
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
    Harness h;
    h.base = make_base(rom);
    h.reference = h.base;
    h.guest = h.base;
    uint64_t seed = 1;
    disturb = true;

    // An unknown request must not reach any native.
    for (int request : {-1, static_cast<int>(FLOW_SEAM_COUNT), 0x7fffffff}) {
        recomp_context ctx = fresh_context();
        ctx.r4 = request;
        lambo_flow_seam(h.guest.data(), &ctx);
    }
    if (!calls.empty()) {
        std::cerr << "An unknown seam request ran a native\n";
        return 1;
    }

    // Every phase, mode, player count and pause state, including values the
    // body ignores, with each transition state. 4 is the port's replay (PAUSE_WATCH), which the oracle does not have.
    for (int phase = 0; phase <= 6; ++phase) {
        for (int mode = 0; mode <= 4; ++mode) {
            for (int players = 0; players <= 5; ++players) {
                for (int pause : {0, 1, 2, 3, 5}) {
                    for (int fade = 0; fade < 3; ++fade) {
                        Fixture f;
                        f.seed = seed++;
                        f.phase = phase;
                        f.mode = mode;
                        f.players = players;
                        f.pause = pause;
                        f.cursor = static_cast<int>(seed % 8u);
                        f.buttons = (seed % 3u) ? 0x1000 : 0;
                        f.fade_step = fade ? 0 : -0x10;
                        f.fade = fade == 2 ? 0 : 0xff - fade * 0x40;
                        f.field = (seed & 2u) ? 16 : 6;
                        f.timer = static_cast<int>(seed % 5u) ? 0x20 + static_cast<int>(seed % 4u) : 0;
                        f.round = static_cast<int>(seed % 4u);
                        f.circuit = static_cast<int>(seed % 6u);
                        f.layout = static_cast<int>((seed >> 1) & 1u);
                        f.reversed = static_cast<int>((seed >> 2) & 1u);
                        force_sky = (seed % 5u) < 2u;
                        fov_add = (seed % 3u) ? 0.0f : 7.5f;
                        if (!h.run(f, 2)) return 1;
                    }
                }
            }
        }
    }
    const unsigned structured = h.fixtures;

    // Every pause-menu entry, button and player count.
    for (int cursor = 0; cursor <= 7; ++cursor) {
        for (int players = 0; players <= 4; ++players) {
            for (int mode = 0; mode <= 3; ++mode) {
                for (int buttons : {0, 0x1000, 0x8000, 0x9000, 0x0fff}) {
                    Fixture f;
                    f.seed = seed++;
                    f.pause = 1;
                    f.cursor = cursor;
                    f.players = players;
                    f.mode = mode;
                    f.buttons = buttons;
                    f.field = (seed & 1u) ? 16 : 6;
                    f.round = static_cast<int>(seed % 3u);
                    if (!h.run(f, 2)) return 1;
                }
            }
        }
    }
    const unsigned menu = h.fixtures - structured;

    // Random combinations over every input the body reads.
    Random r{0x5eedf10full};
    for (unsigned n = 0; n < 3000; ++n) {
        Fixture f;
        f.seed = seed++;
        f.phase = r.pick({0, 1, 2, 3, 3, 3, 4, 5, 5});
        f.mode = r.range(0, 4);
        f.players = r.pick({0, 1, 1, 2, 2, 3, 4, 5});
        f.pause = r.pick({0, 0, 0, 1, 2, 2, 3});
        f.cursor = r.range(0, 7);
        f.buttons = r.pick({0, 0, 0x1000, 0x8000, 0x9000, 0xffff});
        f.fade_step = r.pick({0, 0, -0x10, 0x10});
        f.fade = r.pick({0xff, 0xff, 0, 0, 0x7f, -1});
        f.field = r.pick({5, 6, 6, 9, 16});
        f.timer = r.pick({0, 1, 2, 0x21, 0x22, 0x23, 300, -1});
        f.round = r.range(0, 3);
        f.circuit = r.range(0, 5);
        f.layout = r.pick({0, 0, 1, 1, 2});
        f.reversed = r.pick({0, 1});
        force_sky = r.chance(50);
        fov_add = r.pick({0, 0, 10, -5}) * 1.0f;
        if (!h.run(f, 3)) return 1;
    }
    if (!compare_all(h.reference, h.guest)) return 1;

    if (!snapshot_replay(h) || !divide_guard(h)) return 1;
    disturb = false;
    force_sky = false;
    fov_add = 0.0f;
    unsigned scripts = 0;
    if (!sequences(h, scripts) || !compare_all(h.reference, h.guest)) return 1;
#ifndef LAMBO_GUEST_VANILLA
    if (mirror_questions == 0 || !mirror_calls.empty()) {
        std::cerr << "With the rear-view mirror off, the frame may only ask for the setting\n";
        return 1;
    }
    unsigned mirrors = 0, refused = 0;
    disturb = true;
    if (!mirror_changes_no_race(h, mirrors, refused)) return 1;
    if (mirrors < 100 || refused < 100) {
        std::cerr << "The mirror was drawn " << mirrors << " times and refused " << refused << " times\n";
        return 1;
    }
#endif

    // Every service, request and query must have run, or the matrix above no
    // longer covers the body.
    for (int id = 1; id <= 42; ++id) {
#ifdef LAMBO_GUEST_VANILLA
        if (id > 28) break;     // host requests and queries
#endif
        if ((id > 28 && id < 32) || hits[static_cast<size_t>(id)]) continue;
        std::cerr << "service " << id << " was never called\n";
        return 1;
    }
    std::cout << "Game-flow parity: " << h.fixtures << " fixtures (" << structured << " structured, "
              << menu << " pause menu, 3000 random), " << scripts << " sequences, " << h.updates
              << " updates, " << h.commands << " display-list commands; snapshot replay and "
              << "divide guard passed\n";
    return 0;
}
