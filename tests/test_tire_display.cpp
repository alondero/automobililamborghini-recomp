// The optional tire condition display, run as compiled guest code through the
// real 2D dispatcher. The game's own emitters and the presentation requests are
// stubs. This checks when, where and in what colour it draws; it is not a
// rendering test. No ROM data is read.
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "../guest/hud_anchor.h"
#include "guest_patch_data.inc"
#include "recomp.h"

extern "C" void lambo_quick_restart(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }     // as the original

extern "C" void func_80050860(uint8_t*, recomp_context*);

namespace {
constexpr uint32_t kCursor = 0x800a39ccu, kTask = 0x800a2bfcu, kTaskBase = 0x800bf240u;
constexpr uint32_t kList = kTaskBase + 0x1c0u, kListEnd = kTaskBase + 0x79c0u;
constexpr uint32_t kRacers = 0x80902000u, kVehicles = 0x80910000u, kChannelVehicles = 0x80901100u;
constexpr uint32_t kPanel = 0x020201b8u, kGood = 0x06aa14ffu, kUsed = 0xffc404ffu, kWorn = 0xff0602ffu,
                   kFinished = 0x380000ffu;
constexpr uint32_t kPinRight = 0xee000000u, kPinReset = 0xef000000u;
bool enabled = false;

gpr address(uint32_t a) { return static_cast<gpr>(static_cast<int32_t>(a)); }
void half(uint8_t* rdram, uint32_t a, int v) { MEM_H(0, address(a)) = static_cast<int16_t>(v); }
void word(uint8_t* rdram, uint32_t a, uint32_t v) { MEM_W(0, address(a)) = static_cast<int32_t>(v); }
uint32_t get_word(uint8_t* rdram, uint32_t a) { return static_cast<uint32_t>(MEM_W(0, address(a))); }
void floating(uint8_t* rdram, uint32_t a, float v) {
    uint32_t bits;
    std::memcpy(&bits, &v, 4);
    word(rdram, a, bits);
}
void require(bool condition, const std::string& message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}

struct Scene {
    int mode = 2, players = 1, layout = 0, pits = 1, difficulty = 0, paused = 0;
    int status[2] = {0, 0}, pit_view[2] = {0, 0};
    float share[2][4] = {{1, 1, 1, 1}, {1, 1, 1, 1}};    // of a new tire, by wheel
    float side = 1.0f;                                   // sign of wheel 0's offset
    uint32_t cursor = kList;
};
struct Rect { float left, top, right, bottom; uint32_t color; bool pinned; };

std::vector<uint8_t> make_memory(const Scene& s) {
    std::vector<uint8_t> memory(0x924000);
    uint8_t* rdram = memory.data();
    for (size_t i = 0; i < sizeof(guest_patch_data); ++i)
        MEM_B(0, address(0x80801000u + static_cast<uint32_t>(i))) = static_cast<int8_t>(guest_patch_data[i]);
    word(rdram, kCursor, s.cursor);
    word(rdram, kTask, kTaskBase);
    half(rdram, 0x800ce6b4, s.mode);
    half(rdram, 0x800ce6a4, s.players);
    half(rdram, 0x800ce7bc, s.layout);
    half(rdram, 0x800ce7b0, s.pits);
    half(rdram, 0x800ce79c, s.difficulty);
    half(rdram, 0x800ce808, s.paused);
    half(rdram, 0x800ce6aa, 1);
    // Every category has the same new grip; docs/CAR_DIFFERENCES.md.
    const float fresh[2][2] = {{0.54f, 0.27f}, {0.90f, 0.45f}};
    for (uint32_t category = 0; category < 8; ++category)
        for (uint32_t d = 0; d < 2; ++d) {
            floating(rdram, 0x8013e290u + category * 8 + d * 4, fresh[0][d]);
            floating(rdram, 0x8013e2d0u + category * 8 + d * 4, fresh[1][d]);
        }
    floating(rdram, 0x8008930cu, 0.75f);
    floating(rdram, 0x80089310u, 0.45f);
    for (uint32_t w = 0; w < 4; ++w) floating(rdram, 0x80089110u + w * 4, (w == 1 || w == 2 ? -85.0f : 85.0f) * s.side);  // ROM values
    for (uint32_t channel = 1; channel <= 4; ++channel) {
        const uint32_t vehicle = 10 - channel, p = (channel - 1) & 1;
        half(rdram, kChannelVehicles + channel * 2, static_cast<int>(vehicle));
        half(rdram, kRacers + channel * 0x84u + 0x02, s.status[p]);
        half(rdram, kRacers + channel * 0x84u + 0x50, s.pit_view[p]);
        half(rdram, kVehicles + vehicle * 0x10cu + 0x0e, static_cast<int>(channel));
        half(rdram, kVehicles + vehicle * 0x10cu + 0x12, static_cast<int>(channel + 2));
        for (uint32_t w = 0; w < 4; ++w)
            floating(rdram, kVehicles + vehicle * 0x10cu + 0xd0 + w * 4, s.share[p][w] * fresh[w / 2][s.difficulty]);
    }
    return memory;
}

// Runs one frame and returns the rectangles it filled, in drawing order.
std::vector<Rect> draw(const Scene& s, std::vector<uint8_t>* after = nullptr) {
    auto memory = make_memory(s);
    uint8_t* rdram = memory.data();
    recomp_context ctx{};
    ctx.r29 = address(0x807ff000);
    ctx.f_odd = &ctx.f0.u32h;
    func_80050860(rdram, &ctx);
    std::vector<Rect> rects;
    uint32_t color = 0;
    bool pinned = false;
    for (uint32_t at = s.cursor; at < get_word(rdram, kCursor); at += 8) {
        const uint32_t w0 = get_word(rdram, at), w1 = get_word(rdram, at + 4);
        if (w0 == 0xfa000000u) color = w1;
        if (w0 == kPinRight) pinned = true;
        if (w0 == kPinReset) pinned = false;
        if (w0 >> 24 == 0xf6)
            rects.push_back({(w1 >> 12 & 0xfff) / 4.0f, (w1 & 0xfff) / 4.0f, (w0 >> 12 & 0xfff) / 4.0f,
                             (w0 & 0xfff) / 4.0f, color, pinned});
    }
    if (after) *after = memory;
    return rects;
}

std::vector<Rect> panels(const std::vector<Rect>& rects) {
    std::vector<Rect> found;
    for (const Rect& r : rects) if (r.color == kPanel) found.push_back(r);
    return found;
}

// The last four rectangles of a player's display are wheels 0 to 3.
uint32_t color_at(float share, int difficulty, int wheel) {
    Scene s;
    s.difficulty = difficulty;
    s.share[0][wheel] = share;
    const auto rects = draw(s);
    require(rects.size() > 4, "the display must draw");
    return rects[rects.size() - 4 + static_cast<size_t>(wheel)].color;
}

bool close(uint32_t a, uint32_t b) {
    for (int shift = 0; shift < 32; shift += 8)
        if (std::abs(int(a >> shift & 0xff) - int(b >> shift & 0xff)) > 2) return false;
    return true;
}
int red(uint32_t c) { return int(c >> 24); }
int green(uint32_t c) { return int(c >> 16 & 0xff); }
} // namespace

extern "C" {
#define SERVICE(name) void name(uint8_t*, recomp_context*) {}
SERVICE(func_8004C070) SERVICE(func_8004CCB4) SERVICE(func_8004D468) SERVICE(func_8004DB08)
SERVICE(func_8005464C) SERVICE(func_80054FFC) SERVICE(func_80056318) SERVICE(func_800583B8)
SERVICE(func_80058464) SERVICE(func_80058530) SERVICE(func_80058614) SERVICE(func_80058770)
SERVICE(func_80058C48) SERVICE(func_80059564) SERVICE(func_80059C2C) SERVICE(func_80066F84)
SERVICE(func_800717E0)
#undef SERVICE
void lambo_hud_blue_bar_removed(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }
void lambo_get_tire_display(uint8_t*, recomp_context* ctx) { ctx->r2 = enabled; }
void lambo_hud_style(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }
void lambo_watch(uint8_t*, recomp_context* ctx) { ctx->f0.u32l = 0; }
void lambo_hud_anchor(uint8_t* rdram, recomp_context* ctx) {
    const int request = static_cast<int>(ctx->r4);
    if (request != HUD_ANCHOR_PIN_RIGHT && request != HUD_ANCHOR_PIN_RESET) return;
    const uint32_t at = get_word(rdram, kCursor);
    word(rdram, at, request == HUD_ANCHOR_PIN_RIGHT ? kPinRight : kPinReset);
    word(rdram, at + 4, 0);
    word(rdram, kCursor, at + 8);
}
void switch_error(const char* name, uint32_t, uint32_t) { std::cerr << name << '\n'; std::abort(); }
recomp_func_t* get_function(int32_t) { std::abort(); }
}

int main() {
    Scene race;
    require(draw(race).empty(), "off by default: nothing may be drawn");
    std::vector<uint8_t> before, after;
    draw(race, &before);
    enabled = true;

    // Single race (2) and championship (3), only with pit stops.
    for (int mode : {2, 3}) {
        race.mode = mode;
        const auto shown = panels(draw(race));
        require(shown.size() == 1 && shown[0].pinned, "one player has one display on the right edge");
        require(shown[0].left >= 220 && shown[0].right <= 300 && shown[0].top >= 92 && shown[0].bottom <= 152,
                "the display must sit between the best lap and the rev counter");
        Scene no_pits = race;
        no_pits.pits = 0;
        require(draw(no_pits).empty(), "a race without pit stops has no wear to show");
    }
    // It reads the race and writes only commands and its stack.
    draw(race, &after);
    Scene single;
    draw(single, &after);
    for (size_t i = 0; i < after.size(); ++i) {
        const uint32_t a = 0x80000000u + static_cast<uint32_t>(i);
        if ((a >= kList && a < kListEnd) || (a >= 0x807fe000u && a < 0x807ff020u) || (a & ~3u) == kCursor) continue;
        require(before[i] == after[i], "the display changed game state");
    }

    for (int finished = 0; finished < 2; ++finished) {
        Scene s;
        (finished ? s.status : s.pit_view)[0] = 1;
        require(draw(s).empty(), "finished cars and the pit view have no display");
    }
    Scene demo;
    demo.mode = 4;
    require(draw(demo).empty(), "the demo has no display");

    // Two players, stacked and side by side. Each keeps to its own view.
    for (int layout : {0, 1}) {
        Scene s;
        s.players = 2;
        s.layout = layout;
        s.share[1][2] = 0.5f;
        const auto rects = draw(s);
        const auto shown = panels(rects);
        require(shown.size() == 2, "two players have two displays");
        require(shown[0].pinned == (layout == 0) && shown[1].pinned == (layout == 0), "only full-width views reach the edge");
        if (layout == 0) require(shown[0].bottom <= 90 && shown[1].top >= 160 && shown[1].bottom <= 210, "stacked views");
        else require(shown[0].left >= 0 && shown[0].right < 160 && shown[1].left >= 160 && shown[1].right <= 320, "side by side");
        require(rects[rects.size() - 2].color == kFinished, "player two shows their own tires");
        require(rects[rects.size() / 2 - 2].color == kGood, "player one keeps their own tires");
        s.pit_view[0] = 1;
        require(panels(draw(s)).size() == 1, "one player's pit stop leaves the other's display");
    }
    for (int players : {3, 4}) {
        Scene s;
        s.players = players;
        require(panels(draw(s)).empty(), "three and four players have no display");
    }

    // Wheels 0 and 1 are the front axle. The side follows the game's offsets.
    for (float side : {1.0f, -1.0f}) {
        Scene s;
        s.side = side;
        const auto rects = draw(s);
        const Rect panel = panels(rects)[0], *tire = &rects[rects.size() - 4];
        const float middle = (panel.left + panel.right) / 2;
        for (int w = 0; w < 4; ++w) {
            const bool left = (w == 0 || w == 3) == (side > 0);
            require(left ? tire[w].right < middle : tire[w].left > middle, "wheel side");
            require(tire[w].left >= panel.left && tire[w].right <= panel.right, "tire inside the panel");
        }
        require(tire[0].bottom < tire[2].top && tire[1].bottom < tire[3].top, "front wheels at the top");
        require(tire[0].left - panel.left == panel.right - tire[1].right ||
                tire[1].left - panel.left == panel.right - tire[0].right, "mirrored axle");
    }

    for (int difficulty : {0, 1}) {
        const float floor = difficulty ? 0.45f : 0.75f;
        for (int wheel = 0; wheel < 4; ++wheel) {
            require(color_at(1.0f, difficulty, wheel) == kGood, "new tire is green");
            require(close(color_at(0.92f, difficulty, wheel), kUsed), "halfway to the notice is yellow");
            require(close(color_at(0.84f, difficulty, wheel), kWorn), "the game's notice is red");
            require(close(color_at(floor, difficulty, wheel), kFinished), "fully worn is dark red");
            // Each step of wear is visible: red rises to the notice, then falls; green only falls.
            uint32_t last = kGood;
            for (float share = 0.99f; share > floor; share -= 0.01f) {
                const uint32_t color = color_at(share, difficulty, wheel);
                require(color != last, "wear must change the colour");
                if (share < 0.92f) require(green(color) <= green(last), "green must not return");
                if (share < 0.83f) require(red(color) < red(last), "worn tires must keep darkening");
                last = color;
            }
        }
    }

    // Too little room in the frame's display list: leave it out.
    Scene full;
    full.cursor = kListEnd - 0x600u;
    require(draw(full).empty(), "a nearly full display list must not get the display");
    std::cout << "tire display passed\n";
}
