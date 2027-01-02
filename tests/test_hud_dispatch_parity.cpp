// Complete USA heads-up display dispatcher parity against the independently
// generated ROM oracle. Emitter stubs record ordered calls with their
// arguments and append marker commands through the shared display-list
// cursor, so the comparison covers persistent RAM, ordered services, ordered
// presentation requests and the command byte stream. The presentation
// requests run the production widescreen natives. This is not a rendering
// test.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <vector>

#include "recomp.h"
#include "guest_patch_data.inc"
#include "lambo_hud_style.h"

extern "C" void lambo_quick_restart(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }     // as the original

static bool replay_offered = false;
extern "C" void lambo_watch(uint8_t*, recomp_context* ctx) { ctx->f0.fl = replay_offered ? 1.0f : 0.0f; }
extern "C" void func_80050860(uint8_t*, recomp_context*);
extern "C" void func_80050860_reference(uint8_t*, recomp_context*);

namespace {
constexpr uint32_t kCursor = 0x800a39ccu;
constexpr uint32_t kText = 0x801797e0u;
constexpr uint32_t kCommands = 0x80300000u;
constexpr uint32_t kMatrices = 0x80380000u;
constexpr uint32_t kStrings = 0x80200000u;
constexpr uint32_t kRacers = 0x80902000u;
constexpr uint32_t kVehicles = 0x80910000u;
constexpr uint32_t kBodies = 0x80901100u;
constexpr size_t kMemory = 0x924000;
// Compiler-owned stack scratch below the shared entry stack pointer.
constexpr size_t kStackLow = 0x7fe000;
constexpr size_t kStackHigh = 0x7ff020;

using Call = std::array<uint32_t, 12>;
std::vector<Call> calls;
bool hide_strip = false;
float rect_aspect = 4.0f / 3.0f;
unsigned matrices_used = 0;
std::array<unsigned, 32> service_hits{};
std::array<unsigned, 16> anchor_hits{};
unsigned strip_queries = 0;
unsigned strips_removed = 0;
unsigned wide_places = 0;

gpr address(uint32_t a) { return static_cast<gpr>(static_cast<int32_t>(a)); }
int16_t& half(uint8_t* rdram, uint32_t a) { return MEM_H(0, address(a)); }
int32_t& word(uint8_t* rdram, uint32_t a) { return MEM_W(0, address(a)); }
int8_t& byte(uint8_t* rdram, uint32_t a) { return MEM_B(0, address(a)); }
void floating(uint8_t* rdram, uint32_t a, float v) {
    uint32_t bits;
    std::memcpy(&bits, &v, 4);
    word(rdram, a) = static_cast<int32_t>(bits);
}

void emit(uint8_t* rdram, uint32_t w0, uint32_t w1) {
    const uint32_t at = static_cast<uint32_t>(word(rdram, kCursor));
    word(rdram, at) = static_cast<int32_t>(w0);
    word(rdram, at + 4) = static_cast<int32_t>(w1);
    word(rdram, kCursor) = static_cast<int32_t>(at + 8);
}

uint32_t text_digest(uint8_t* rdram, uint32_t pointer) {
    uint32_t digest = 2166136261u;
    for (unsigned i = 0; i < 24; ++i) {
        const uint8_t c = static_cast<uint8_t>(byte(rdram, pointer + i));
        digest = (digest ^ c) * 16777619u;
        if (!c) break;
    }
    return digest;
}

void write_text(uint8_t* rdram, const char* value) {
    for (unsigned i = 0;; ++i) {
        byte(rdram, kText + i) = value[i];
        if (!value[i]) break;
    }
}

// Arguments are captured by signature: integer registers, the two float
// registers, then outgoing stack words. Unused stack words are never read.
enum : unsigned { A0 = 1, A1 = 2, A2 = 4, A3 = 8, F12 = 16, F14 = 32, S10 = 64, S14 = 128, S18 = 256, TEXT = 512 };
void service(int id, unsigned shape, uint8_t* rdram, recomp_context* ctx) {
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
    if (shape & TEXT) e[10] = text_digest(rdram, e[1]);
    e[11] = static_cast<uint32_t>(word(rdram, kCursor));
    calls.push_back(e);
    ++service_hits[static_cast<size_t>(id)];
    uint32_t digest = 2166136261u;
    for (uint32_t value : e) digest = (digest ^ value) * 16777619u;
    emit(rdram, 0xc0000000u | static_cast<uint32_t>(id), digest);
}

// Gauge and map emitters load matrices; the production bracket reset walks
// the commands between a pin and its reset and shifts those matrices.
void emit_matrix(uint8_t* rdram, uint32_t seed) {
    const uint32_t matrix = kMatrices + (matrices_used++ % 256u) * 0x40u;
    for (unsigned i = 0; i < 0x40; i += 4)
        word(rdram, matrix + i) = static_cast<int32_t>(seed * 2654435761u + i * 40503u);
    emit(rdram, 0x01020040u, matrix & 0x00ffffffu);
}

void anchor(int id) {
    Call e{};
    e[0] = 0x100u + static_cast<uint32_t>(id);
    calls.push_back(e);
    ++anchor_hits[static_cast<size_t>(id)];
}
} // namespace

namespace lambo::config {
static int hud_style_setting = 0;
int choice(Choice setting) { return setting == Choice::HudStyle ? hud_style_setting : 0; }
// The original has no such display; tests/test_tire_display.cpp covers its picture.
static bool tire_display_setting = false;
static unsigned tire_display_queries = 0;
bool tire_display() { ++tire_display_queries; return tire_display_setting; }
bool remove_blue_hud_bar() {
    Call e{};
    e[0] = 0x200u;
    calls.push_back(e);
    ++strip_queries;
    if (hide_strip) ++strips_removed;
    return hide_strip;
}
}

extern "C" {
uint32_t lambo_ws_get_hud_rect_aspect_bits(void) {
    uint32_t bits;
    std::memcpy(&bits, &rect_aspect, 4);
    return bits;
}

// The production natives are linked under hud_host_* names so each request
// is recorded before it runs.
#define ANCHOR(name, id) \
    void hud_host_##name(uint8_t*); \
    void lambo_ws_##name(uint8_t* rdram) { anchor(id); hud_host_##name(rdram); }
ANCHOR(split_wide_end, 0)
ANCHOR(pin_left, 1)
ANCHOR(pin_right, 2)
ANCHOR(pin_reset, 3)
ANCHOR(minimap_pin, 4)
ANCHOR(minimap_pin_2p, 5)
ANCHOR(minimap_reset, 6)
ANCHOR(quad_text_begin, 7)
ANCHOR(quad_left, 8)
ANCHOR(quad_right, 9)
ANCHOR(quad_quarter_left, 10)
ANCHOR(quad_quarter_right, 11)
ANCHOR(quad_none, 12)
ANCHOR(quad_panel_pin, 13)
ANCHOR(quad_panel_reset, 14)
ANCHOR(quad_text_end, 15)
#undef ANCHOR

// Frozen oracle hooks. The request table is independent of the production
// switch in src/lambo_hud.cpp.
void hud_reference_anchor(uint8_t* rdram, int request) {
    static void (*const table[16])(uint8_t*) = {
        lambo_ws_split_wide_end, lambo_ws_pin_left, lambo_ws_pin_right, lambo_ws_pin_reset,
        lambo_ws_minimap_pin, lambo_ws_minimap_pin_2p, lambo_ws_minimap_reset,
        lambo_ws_quad_text_begin, lambo_ws_quad_left, lambo_ws_quad_right,
        lambo_ws_quad_quarter_left, lambo_ws_quad_quarter_right, lambo_ws_quad_none,
        lambo_ws_quad_panel_pin, lambo_ws_quad_panel_reset, lambo_ws_quad_text_end};
    table[request](rdram);
}

void hud_reference_blue_strip(uint8_t* rdram, recomp_context* ctx) {
    if (!lambo::config::remove_blue_hud_bar()) return;
    const gpr command = ctx->r11;
    if (static_cast<uint32_t>(MEM_W(0, command)) != 0x06000000u ||
        static_cast<uint32_t>(MEM_W(4, command)) != 0x80167170u) return;
    MEM_W(0, command) = 0;
    MEM_W(4, command) = 0;
}

void hud_reference_place_text(uint8_t* rdram, int place) {
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%d", place);
    write_text(rdram, buffer);
}

void func_8004C070(uint8_t* rdram, recomp_context* ctx) { service(1, A0 | A1 | A2 | A3 | S10 | TEXT, rdram, ctx); }
void func_8004CCB4(uint8_t* rdram, recomp_context* ctx) { service(2, A0 | A1 | A2 | A3 | TEXT, rdram, ctx); }
void func_8004D468(uint8_t* rdram, recomp_context* ctx) { service(3, A0 | A1 | A2 | A3 | TEXT, rdram, ctx); }
void func_8004DB08(uint8_t* rdram, recomp_context* ctx) {
    service(4, A0 | A1 | A2, rdram, ctx);
    char buffer[24];
    std::snprintf(buffer, sizeof(buffer), "%d", static_cast<int32_t>(ctx->r4));
    write_text(rdram, buffer);
}
void func_8005464C(uint8_t* rdram, recomp_context* ctx) {
    service(5, A0 | A1 | A2, rdram, ctx);
    char buffer[24];
    std::snprintf(buffer, sizeof(buffer), "%x'%x\"%x", static_cast<uint32_t>(ctx->r4) & 0xfffu,
        static_cast<uint32_t>(ctx->r5) & 0xfffu, static_cast<uint32_t>(ctx->r6) & 0xfffu);
    write_text(rdram, buffer);
}
void func_80054FFC(uint8_t* rdram, recomp_context* ctx) {
    service(6, F12 | F14 | A2 | A3 | S10 | S14, rdram, ctx);
    emit_matrix(rdram, ctx->f12.u32l);
    emit_matrix(rdram, ctx->f14.u32l);
}
void func_80056318(uint8_t* rdram, recomp_context* ctx) {
    service(7, A0 | A1 | A2 | A3 | S10 | S14 | S18, rdram, ctx);
    emit_matrix(rdram, static_cast<uint32_t>(ctx->r5));
}
void func_800583B8(uint8_t* rdram, recomp_context* ctx) { service(8, A0 | A1 | A2, rdram, ctx); }
void func_80058464(uint8_t* rdram, recomp_context* ctx) { service(9, A0 | A1 | A2, rdram, ctx); }
void func_80058530(uint8_t* rdram, recomp_context* ctx) { service(10, A0 | A1 | A2, rdram, ctx); }
void func_80058614(uint8_t* rdram, recomp_context* ctx) { service(11, A0 | A1 | A2, rdram, ctx); }
void func_80058770(uint8_t* rdram, recomp_context* ctx) { service(12, A0 | A1 | A2, rdram, ctx); }
void func_80058C48(uint8_t* rdram, recomp_context* ctx) { service(13, A0 | A1 | A2 | A3, rdram, ctx); }
void func_80059564(uint8_t* rdram, recomp_context* ctx) { service(14, A0 | A1 | A2 | A3 | S10, rdram, ctx); }
void func_80059C2C(uint8_t* rdram, recomp_context* ctx) { service(15, A0 | A1 | A2 | A3 | S10, rdram, ctx); }
void func_80066F84(uint8_t* rdram, recomp_context* ctx) { service(16, A0 | A1 | A2 | A3 | S10, rdram, ctx); }
void func_800717E0(uint8_t* rdram, recomp_context* ctx) {
    service(17, A0, rdram, ctx);
    emit_matrix(rdram, static_cast<uint32_t>(ctx->r4));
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
struct Random {
    uint64_t state;
    uint32_t next() {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<uint32_t>(state >> 33);
    }
    int pick(std::initializer_list<int> values) {
        return *(values.begin() + next() % values.size());
    }
    int range(int low, int high) { return low + static_cast<int>(next() % static_cast<uint32_t>(high - low + 1)); }
    bool chance(unsigned percent) { return next() % 100u < percent; }
};

std::vector<uint8_t> make_base(const std::vector<uint8_t>& rom) {
    std::vector<uint8_t> memory(kMemory, 0);
    auto* rdram = memory.data();
    // Linear main-image data supplies the read-only float and double
    // constants at 0x8008E558..0x8008E5C0 and the halfword at 0x8008C188.
    for (size_t off = 0x80c00; off < 0x90c00; ++off)
        byte(rdram, 0x80080000u + static_cast<uint32_t>(off - 0x80c00)) = static_cast<int8_t>(rom[off]);
    for (size_t i = 0; i < sizeof(guest_patch_data); ++i)
        byte(rdram, 0x80801000u + static_cast<uint32_t>(i)) = static_cast<int8_t>(guest_patch_data[i]);
    // Both string-pointer tables (0x8013E6BC..0x8013E7B4) and the entries
    // just below them that a zero place indexes.
    for (unsigned i = 0; i < 96; ++i) {
        const uint32_t string = kStrings + i * 0x20u;
        char label[0x20];
        const int length = std::snprintf(label, sizeof(label), "S%u", i * 7u);
        for (int c = 0; c <= length; ++c) byte(rdram, string + static_cast<uint32_t>(c)) = label[c];
        for (unsigned pad = 0; pad < i % 9u; ++pad)
            byte(rdram, string + static_cast<uint32_t>(length) + pad) = static_cast<int8_t>('a' + pad);
        byte(rdram, string + static_cast<uint32_t>(length) + i % 9u) = 0;
        word(rdram, 0x8013e680u + i * 4u) = static_cast<int32_t>(string);
    }
    return memory;
}

struct Fixture {
    uint64_t seed;
    int mode;
    int players;
    int layout;
    int finished;
    int pit;
    int paused;
    int field;
    int start_phase;
    int start_timer;
    bool forced;
};

void configure(std::vector<uint8_t>& memory, const Fixture& f) {
    auto* rdram = memory.data();
    Random r{f.seed * 0x9e3779b97f4a7c15ull + 0x1234567ull};
    word(rdram, kCursor) = static_cast<int32_t>(kCommands + (r.next() % 64u) * 8u);
    half(rdram, 0x800ce6b4) = static_cast<int16_t>(f.mode);
    half(rdram, 0x800ce6a4) = static_cast<int16_t>(f.players);
    half(rdram, 0x800ce7bc) = static_cast<int16_t>(f.layout);
    half(rdram, 0x800ce808) = static_cast<int16_t>(f.paused);
    half(rdram, 0x800ce6b0) = static_cast<int16_t>(f.start_phase);
    half(rdram, 0x800ce7c4) = static_cast<int16_t>(f.start_timer);
    half(rdram, 0x800ce6aa) = static_cast<int16_t>(r.range(1, f.field));
    half(rdram, 0x800ce802) = static_cast<int16_t>(r.pick({0, 0, 1, -1}));
    half(rdram, 0x800ce76e) = static_cast<int16_t>(r.pick({0, 7, 123, 999, -5, 32767}));
    half(rdram, 0x800ce7b0) = static_cast<int16_t>(r.pick({0, 1, 1, -1}));
    half(rdram, 0x800ce810) = static_cast<int16_t>(r.range(0, 6));
    half(rdram, 0x800a39da) = static_cast<int16_t>(r.range(0, 3));
    half(rdram, 0x800a3a10) = static_cast<int16_t>(r.pick({0, 0, 1, 0x8000}));
    word(rdram, 0x800a2d00) = static_cast<int32_t>(r.next());
    half(rdram, 0x800a2d08) = static_cast<int16_t>(r.pick({0xff, 0xff, 0, 0x1ff, -1}));
    floating(rdram, 0x800ce790, static_cast<float>(r.range(-40, 80)) * 0.125f);
    half(rdram, 0x8009869c) = static_cast<int16_t>(r.range(-3, 30));
    half(rdram, 0x800986a0) = static_cast<int16_t>(r.range(-3, 30));
    half(rdram, 0x800986c8) = static_cast<int16_t>(r.range(-3, 30));
    half(rdram, 0x800986d8) = static_cast<int16_t>(r.range(-3, 30));
    half(rdram, 0x800986e8) = static_cast<int16_t>(r.range(-3, 30));
    half(rdram, 0x800986f0) = static_cast<int16_t>(r.pick({0, 1, 5, -2, 300}));
    half(rdram, 0x800986f8) = static_cast<int16_t>(r.range(-200, 200));
    half(rdram, 0x80098700) = static_cast<int16_t>(r.pick({0, 0, 1, 2, 60, -1}));
    half(rdram, 0x80098718) = static_cast<int16_t>(r.pick({0, 0, 1, 1, 2, 2, 3, -1}));
    half(rdram, 0x80098728) = static_cast<int16_t>(r.pick({0, 1, 5, 12, 17, 18, 19, 20, 28, 29, 30, 40, -4, 300}));
    half(rdram, 0x80098730) = static_cast<int16_t>(r.range(-3, 30));
    half(rdram, 0x80098830) = static_cast<int16_t>(r.range(-300, 300));
    for (unsigned i = 0; i < 4; ++i) {
        half(rdram, 0x800986b0 + i * 2) = static_cast<int16_t>(r.pick({0, 0, 1, 3, 10}));
        half(rdram, 0x800986c0 + i * 2) = static_cast<int16_t>(r.pick({0, 0, 1, 2, 90, -1}));
        half(rdram, 0x800986d0 + i * 2) = static_cast<int16_t>(r.pick({0, 1, 4, -1, 200}));
        half(rdram, 0x800986e0 + i * 2) = static_cast<int16_t>(r.pick({0, 0, 1, 2, 45, -1}));
        half(rdram, 0x800987e8 + i * 2) = static_cast<int16_t>(r.pick({0, 0, 1, 2, 300, -1, -300}));
        half(rdram, 0x800a3a00 + i * 2) = static_cast<int16_t>(
            r.pick({0, 0x0800, 0x0400, 0x0c00, 0x8000, 0x2000, 0xa000, 0xffff, 0x5fff, 0x00ff}));
        half(rdram, 0x800a39f8 + i * 2) = static_cast<int16_t>(r.pick({0, 0x0001, 0x8000, 0x1234}));
    }
    half(rdram, 0x800a39f6) = static_cast<int16_t>(r.pick({0, 0x4000}));
    for (unsigned i = 0; i < 7; ++i) {
        half(rdram, 0x801797d0 + i * 2) = static_cast<int16_t>(r.pick({0, 1, -1, 7}));
        half(rdram, 0x80166f48 + i * 2) = static_cast<int16_t>(r.range(0, 36));
    }
    // Time and colour halfword runs handed to the text formatter.
    for (uint32_t a = 0x80098760; a < 0x80098900; a += 2)
        half(rdram, a) = static_cast<int16_t>(r.pick({0, 1, 9, 59, 99, -1, 600}));
    for (uint32_t a = 0x80098ca0; a < 0x80098d40; a += 2)
        half(rdram, a) = static_cast<int16_t>(r.pick({0, 1, 9, 59, 99, -1, 600}));
    half(rdram, 0x800987e8) = static_cast<int16_t>(r.pick({0, 0, 1, 300, -1}));
    // Per-category halfwords at 0x8013E0F2, stride 0x34, categories -1..24.
    for (unsigned i = 0; i < 26; ++i)
        half(rdram, 0x8013e0be + i * 0x34) = static_cast<int16_t>(r.pick({0, 80, 240, 9000, -7}));

    const unsigned shift = r.next() % 17u;
    for (unsigned c = 0; c < 17; ++c) {
        half(rdram, kBodies + c * 2) = static_cast<int16_t>((c + shift) % 17u);
        const uint32_t racer = kRacers + c * 0x84u;
        const bool forced = f.forced && c >= 1 && c <= 4;
        half(rdram, racer + 0x02) = static_cast<int16_t>(
            forced ? ((f.finished >> (c - 1)) & 1) : r.pick({0, 0, 0, 1, 2, -1}));
        half(rdram, racer + 0x04) = static_cast<int16_t>(r.range(1, f.field));
        half(rdram, racer + 0x06) = static_cast<int16_t>(
            r.chance(8) ? r.pick({0, -1, 17, 100}) : r.range(1, f.field));
        half(rdram, racer + 0x08) = static_cast<int16_t>(r.pick({0, 1, 1, 2, 3, 4, 5, 6, 9, -1}));
        floating(rdram, racer + 0x38, static_cast<float>(r.range(0, 200)));
        half(rdram, racer + 0x50) = static_cast<int16_t>(
            forced ? ((f.pit >> (c - 1)) & 1) : r.pick({0, 0, 0, 1, 5, -1}));
        const uint32_t vehicle = kVehicles + c * 0x10cu;
        half(rdram, vehicle + 0x12) = static_cast<int16_t>(r.chance(5) ? -1 : r.range(0, 24));
        word(rdram, vehicle + 0x40) = static_cast<int32_t>(r.next());
        word(rdram, vehicle + 0x44) = static_cast<int32_t>(r.next());
        word(rdram, vehicle + 0x90) = r.pick({0, 1, 59, 120, 333, 999, -40, 70000, 0x7fffffff});
        half(rdram, vehicle + 0x9e) = static_cast<int16_t>(r.pick({0, 900, 3000, 3001, 3002, 7000, -1, 32767}));
        half(rdram, vehicle + 0xa8) = static_cast<int16_t>(r.pick({0, 0, 1, 2, 3, 4, 5, 6, 9, -1}));
    }
}

bool compare_calls(const std::vector<Call>& expected, const std::vector<Call>& actual,
                   unsigned fixture, int step) {
    if (expected == actual) return true;
    std::cerr << "HUD call mismatch fixture " << fixture << " step " << step
              << " reference=" << expected.size() << " guest=" << actual.size() << '\n';
    const size_t limit = std::min(expected.size(), actual.size());
    for (size_t i = 0; i < limit; ++i) {
        if (expected[i] == actual[i]) continue;
        std::cerr << "first differing call " << i << std::hex;
        std::cerr << "\n  reference:";
        for (uint32_t v : expected[i]) std::cerr << ' ' << v;
        std::cerr << "\n  guest:    ";
        for (uint32_t v : actual[i]) std::cerr << ' ' << v;
        std::cerr << std::dec << '\n';
        if (i) std::cerr << "previous call id " << std::hex << expected[i - 1][0] << std::dec << '\n';
        return false;
    }
    if (limit) std::cerr << "last shared call id " << std::hex << expected[limit - 1][0] << std::dec << '\n';
    return false;
}

bool compare_ram(const std::vector<uint8_t>& expected, const std::vector<uint8_t>& actual,
                 unsigned fixture, int step) {
    if (std::memcmp(expected.data(), actual.data(), kStackLow) == 0 &&
        std::memcmp(expected.data() + kStackHigh, actual.data() + kStackHigh,
                    expected.size() - kStackHigh) == 0) return true;
    for (size_t i = 0; i < expected.size(); ++i) {
        if (i >= kStackLow && i < kStackHigh) continue;
        if (expected[i] == actual[i]) continue;
        uint32_t left{}, right{};
        std::memcpy(&left, expected.data() + (i & ~size_t(3)), 4);
        std::memcpy(&right, actual.data() + (i & ~size_t(3)), 4);
        std::cerr << "HUD RAM mismatch fixture " << fixture << " step " << step << " at "
                  << std::hex << (0x80000000u + (i & ~size_t(3))) << " reference=" << left
                  << " guest=" << right << std::dec << '\n';
        return false;
    }
    return false;
}

recomp_context fresh_context() {
    recomp_context ctx{};
    ctx.r29 = address(0x807ff000);
    ctx.r31 = address(0x80000000);
    return ctx;
}

struct Harness {
    std::vector<uint8_t> base;
    std::vector<uint8_t> reference;
    std::vector<uint8_t> guest;
    unsigned fixtures = 0;
    unsigned updates = 0;
    unsigned commands = 0;

    bool run(const Fixture& f, int steps, bool strip_hidden, float aspect) {
        // Only the configured and written regions differ from the base.
        static const std::pair<size_t, size_t> dirty[] = {
            {0x080000, 0x400000}, {kStackLow, kMemory}};
        for (auto [low, high] : dirty) {
            std::memcpy(reference.data() + low, base.data() + low, high - low);
        }
        configure(reference, f);
        for (auto [low, high] : dirty) {
            std::memcpy(guest.data() + low, reference.data() + low, high - low);
        }
        hide_strip = strip_hidden;
        rect_aspect = aspect;
        recomp_context reference_ctx = fresh_context();
        recomp_context guest_ctx = fresh_context();
        reference_ctx.f_odd = &reference_ctx.f0.u32h;
        guest_ctx.f_odd = &guest_ctx.f0.u32h;
        for (int step = 0; step < steps; ++step) {
            calls.clear();
            matrices_used = 0;
            const uint32_t before = static_cast<uint32_t>(word(reference.data(), kCursor));
            func_80050860_reference(reference.data(), &reference_ctx);
            const auto expected = calls;
            calls.clear();
            matrices_used = 0;
            func_80050860(guest.data(), &guest_ctx);
            if (!compare_calls(expected, calls, fixtures, step)) return describe(f);
            if (!compare_ram(reference, guest, fixtures, step)) return describe(f);
            commands += (static_cast<uint32_t>(word(guest.data(), kCursor)) - before) / 8u;
            if (static_cast<int16_t>(half(guest.data(), kRacers + 0x8a)) >= 10) ++wide_places;
            ++updates;
        }
        ++fixtures;
        return true;
    }

    bool describe(const Fixture& f) const {
        std::cerr << "fixture seed=" << f.seed << " mode=" << f.mode << " players=" << f.players
                  << " layout=" << f.layout << " paused=" << f.paused << " field=" << f.field
                  << " start_phase=" << f.start_phase << " start_timer=" << f.start_timer << '\n';
        return false;
    }
};

// A HUD style that the host draws may change nothing but the display list: the
// countdown, notices, banners and pause menu run in the same function.
bool native_style_keeps_the_race(const std::vector<uint8_t>& base) {
    constexpr uint32_t kRaceState[][2] = {      // every halfword that the dispatcher owns
        {0x80098696, 0x80098840}, {0x800987e0, 0x80098860}, {0x800a39f0, 0x800a3a20},
        {0x800ce6a0, 0x800ce820}, {0x801797d0, 0x801797e0}, {0x80902000, 0x80902900}, {0x80910000, 0x80911200}};
    unsigned dropped = 0;
    for (unsigned n = 0; n < 400; ++n) {
        Fixture f{};
        f.seed = 90000 + n;
        f.mode = static_cast<int>(n % 5u);
        f.players = 1 + static_cast<int>(n % 4u);
        f.layout = static_cast<int>(n >> 2 & 1u);
        f.paused = n % 7u == 0;
        f.field = n & 1u ? 16 : 6;
        f.finished = static_cast<int>(n >> 3 & 3u);
        f.forced = true;
        f.start_phase = 2;
        f.start_timer = static_cast<int>(n % 150u) * 2;
        std::vector<uint8_t> original = base;
        configure(original, f);
        std::vector<uint8_t> native = original;
        recomp_context contexts[2] = {fresh_context(), fresh_context()};
        contexts[0].f_odd = &contexts[0].f0.u32h;
        contexts[1].f_odd = &contexts[1].f0.u32h;
        for (int step = 0; step < 3; ++step) {
            const uint32_t before = static_cast<uint32_t>(word(native.data(), kCursor));
            lambo::config::hud_style_setting = 0;
            matrices_used = 0;
            func_80050860(original.data(), &contexts[0]);
            lambo::config::hud_style_setting = 1 + static_cast<int>(n % 3u);
            lambo::config::tire_display_setting = n % 2u != 0;
            matrices_used = 0;
            func_80050860(native.data(), &contexts[1]);
            lambo::config::tire_display_setting = false;
            for (const auto& range : kRaceState)
                if (std::memcmp(original.data() + (range[0] - 0x80000000u & ~3u), native.data() + (range[0] - 0x80000000u & ~3u),
                                range[1] - range[0])) {
                    std::cerr << "a native HUD style changed the race state after " << std::hex << range[0] << '\n';
                    return false;
                }
            const uint32_t added = (static_cast<uint32_t>(word(native.data(), kCursor)) - before) / 8u;
            if (f.mode == 4 ? word(native.data(), kCursor) != word(original.data(), kCursor) : added > 8) {
                std::cerr << "a native HUD style left " << added << " commands in mode " << f.mode << '\n';
                return false;
            }
            dropped += f.mode != 4;
        }
    }
    lambo::config::hud_style_setting = 0;
    return dropped != 0;
}

// The port's two entries are in the menu, and the game's seven enable halfwords stay the
// only ones: what follows them is not the port's.
bool port_entries_stay_inside(const std::vector<uint8_t>& base) {
    constexpr uint32_t kShown = 0x801797d0, kAfter = kShown + 7 * 2;
    constexpr int kPhotoMode = 7;
    for (int mode = 0; mode < 4; ++mode) {
        Fixture f{};
        f.seed = 70000u + static_cast<uint64_t>(mode);
        f.mode = mode;
        f.players = 1;
        f.field = 6;
        f.paused = 1;
        f.start_phase = 2;
        std::vector<uint8_t> memory = base;
        configure(memory, f);
        uint8_t* const rdram = memory.data();
        half(rdram, kAfter) = 0x1234;
        half(rdram, 0x800ce810) = 5;            // on the replay, and down to the photo mode
        half(rdram, 0x800a39da) = 0;
        half(rdram, 0x800a3a00) = 0x0400;
        recomp_context ctx = fresh_context();
        ctx.f_odd = &ctx.f0.u32h;
        replay_offered = true;
        calls.clear();
        matrices_used = 0;
        func_80050860(rdram, &ctx);
        replay_offered = false;
        const int cursor = half(rdram, 0x800ce810), after = half(rdram, kAfter);
        if (half(rdram, kShown + 5 * 2) != 1 || cursor != kPhotoMode || after != 0x1234) {
            std::cerr << "the port's pause entries: mode " << mode << ", cursor " << cursor << ", after the game's entries "
                      << std::hex << after << std::dec << '\n';
            return false;
        }
    }
    return true;
}
} // namespace

int main(int argc, char** argv) {
    lambo::hud::native_ready = true;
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
    static const float aspects[] = {4.0f / 3.0f, 16.0f / 9.0f, 21.0f / 9.0f};
    uint64_t seed = 1;

    // Structured matrix: every race mode and player count (including the
    // counts the dispatcher ignores), both two-player layouts, running and
    // paused, stock and expanded fields, every finished and pit combination
    // of the first two players, with the strip on and off at each aspect.
    for (int mode = 0; mode <= 4; ++mode) {
        for (int players = 0; players <= 5; ++players) {
            for (int layout = 0; layout < 2; ++layout) {
                if (layout && players != 2) continue;
                for (int paused = 0; paused <= 2; ++paused) {
                    for (int field : {6, 16}) {
                        for (int state = 0; state < 16; ++state) {
                            Fixture f{};
                            f.seed = seed++;
                            f.mode = mode;
                            f.players = players;
                            f.layout = layout;
                            f.paused = paused;
                            f.field = field;
                            f.finished = (state & 3) | ((state & 1) << 2) | ((state & 2) << 2);
                            f.pit = (state >> 2) | ((state >> 2) << 2);
                            f.forced = true;
                            f.start_phase = static_cast<int>(seed % 4u);
                            f.start_timer = static_cast<int>((seed * 37u) % 0x130u) & ~1;
                            if (!h.run(f, 2, (seed & 1u) != 0, aspects[seed % 3u])) return 1;
                        }
                    }
                }
            }
        }
    }
    const unsigned structured = h.fixtures;

    // Start sequence: every even and odd timer value across its whole range
    // in each phase, so each sound, latch and countdown threshold is crossed.
    for (int timer = -4; timer <= 0x12c; ++timer) {
        for (int phase = 1; phase <= 3; ++phase) {
            Fixture f{};
            f.seed = seed++;
            f.mode = static_cast<int>(seed % 5u);
            f.players = 1 + static_cast<int>(seed % 4u);
            f.layout = static_cast<int>(seed & 1u);
            f.paused = (seed % 7u) == 0 ? 1 : 0;
            f.field = (seed & 2u) ? 16 : 6;
            f.start_phase = phase;
            f.start_timer = timer;
            if (!h.run(f, 2, false, aspects[seed % 3u])) return 1;
        }
    }
    const unsigned start_sweep = h.fixtures - structured;

    // Random matrix over every input the body reads, three updates each.
    Random r{0x5eed1234abcdull};
    for (unsigned n = 0; n < 2400; ++n) {
        Fixture f{};
        f.seed = seed++;
        f.mode = r.pick({0, 1, 1, 2, 3, 4});
        f.players = r.pick({1, 1, 2, 2, 3, 4, 4, 0, 5, -1});
        f.layout = r.pick({0, 0, 1, -1});
        f.paused = r.pick({0, 0, 0, 1, 1, 2});
        f.field = r.pick({6, 6, 9, 10, 16});
        f.start_phase = r.pick({0, 1, 2, 2, 3});
        f.start_timer = r.pick({-2, 0, 18, 19, 20, 98, 100, 148, 150, 198, 200, 238, 240, 248, 250,
                                289, 290, 291, 296, 297, 298, 300, 0x7ffe});
        if (!h.run(f, 3, r.chance(40), aspects[r.next() % 3u])) return 1;
    }

    // Snapshot replay: restoring RAM after an update must reproduce the next
    // update's state and ordered calls exactly.
    Fixture replay{};
    replay.seed = 777;
    replay.mode = 1;
    replay.players = 2;
    replay.field = 16;
    replay.start_phase = 2;
    replay.start_timer = 0xee;
    auto first = h.base;
    configure(first, replay);
    hide_strip = false;
    rect_aspect = 16.0f / 9.0f;
    recomp_context ctx = fresh_context();
    ctx.f_odd = &ctx.f0.u32h;
    matrices_used = 0;
    func_80050860(first.data(), &ctx);
    const auto snapshot = first;
    calls.clear();
    matrices_used = 0;
    func_80050860(first.data(), &ctx);
    const auto expected_calls = calls;
    auto restored = snapshot;
    recomp_context restored_ctx = fresh_context();
    restored_ctx.f_odd = &restored_ctx.f0.u32h;
    calls.clear();
    matrices_used = 0;
    func_80050860(restored.data(), &restored_ctx);
    if (calls != expected_calls || !compare_ram(first, restored, 0, 2)) {
        std::cerr << "HUD snapshot replay mismatch\n";
        return 1;
    }

#ifndef LAMBO_GUEST_VANILLA
    if (!native_style_keeps_the_race(h.base)) return 1;
    if (!port_entries_stay_inside(h.base)) return 1;
#endif

    // Every emitter, every presentation request and both strip states must
    // have been exercised, or the matrix above no longer covers the body.
    for (int id = 1; id <= 17; ++id) {
        if (!service_hits[static_cast<size_t>(id)]) {
            std::cerr << "emitter " << id << " was never called\n";
            return 1;
        }
    }
#ifndef LAMBO_GUEST_VANILLA
    for (int id = 0; id < 16; ++id) {
        if (!anchor_hits[static_cast<size_t>(id)]) {
            std::cerr << "presentation request " << id << " was never sent\n";
            return 1;
        }
    }
    if (!strip_queries || !strips_removed || strips_removed == strip_queries || !wide_places) {
        std::cerr << "strip or two-digit place coverage is missing\n";
        return 1;
    }
#endif

    std::cout << "HUD dispatcher parity: " << h.fixtures << " fixtures (" << structured
              << " structured, " << start_sweep << " start sequence, 2400 random), " << h.updates
              << " updates, " << h.commands << " display-list commands; strip queries="
              << strip_queries / 2 << "; snapshot replay passed\n";
    return 0;
}
