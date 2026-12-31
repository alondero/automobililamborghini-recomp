// Host seams of the guest 2D dispatcher: the strip query and the
// presentation-request switch. The guest-side strip rewrite and its command
// neighbours are covered by tests/test_hud_dispatch_parity.cpp.
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <vector>

#include "recomp.h"
#include "../guest/hud_anchor.h"
#include "lambo_hud_style.h"

extern "C" void lambo_hud_anchor(uint8_t*, recomp_context*);
extern "C" void lambo_hud_blue_bar_removed(uint8_t*, recomp_context*);
extern "C" void lambo_get_tire_display(uint8_t*, recomp_context*);
extern "C" void lambo_hud_style(uint8_t*, recomp_context*);
namespace lambo::config {
static bool hide_bar = false;
bool remove_blue_hud_bar() { return hide_bar; }
static bool show_tires = false;
bool tire_display() { return show_tires; }
static int chosen_style = 0;
int choice(Choice setting) { return setting == Choice::HudStyle ? chosen_style : 0; }
}

static std::vector<int> requests;
static uint8_t* seen_rdram = nullptr;
extern "C" {
#define NATIVE(name, id) \
    void lambo_ws_##name(uint8_t* rdram) { seen_rdram = rdram; requests.push_back(id); }
NATIVE(split_wide_end, HUD_ANCHOR_SPLIT_WIDE_END)
NATIVE(pin_left, HUD_ANCHOR_PIN_LEFT)
NATIVE(pin_right, HUD_ANCHOR_PIN_RIGHT)
NATIVE(pin_reset, HUD_ANCHOR_PIN_RESET)
NATIVE(minimap_pin, HUD_ANCHOR_MINIMAP_PIN)
NATIVE(minimap_pin_2p, HUD_ANCHOR_MINIMAP_PIN_2P)
NATIVE(minimap_reset, HUD_ANCHOR_MINIMAP_RESET)
NATIVE(quad_text_begin, HUD_ANCHOR_QUAD_TEXT_BEGIN)
NATIVE(quad_left, HUD_ANCHOR_QUAD_LEFT)
NATIVE(quad_right, HUD_ANCHOR_QUAD_RIGHT)
NATIVE(quad_quarter_left, HUD_ANCHOR_QUAD_QUARTER_LEFT)
NATIVE(quad_quarter_right, HUD_ANCHOR_QUAD_QUARTER_RIGHT)
NATIVE(quad_none, HUD_ANCHOR_QUAD_NONE)
NATIVE(quad_panel_pin, HUD_ANCHOR_QUAD_PANEL_PIN)
NATIVE(quad_panel_reset, HUD_ANCHOR_QUAD_PANEL_RESET)
NATIVE(quad_text_end, HUD_ANCHOR_QUAD_TEXT_END)
#undef NATIVE
}

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}

int main() {
    std::vector<uint8_t> memory(8 * 1024 * 1024);
    uint8_t* rdram = memory.data();
    const std::vector<uint8_t> before = memory;
    recomp_context context{};

    context.r2 = 0x55;
    lambo_hud_blue_bar_removed(rdram, &context);
    require(context.r2 == 0, "default must report the strip as kept");
    lambo::config::hide_bar = true;
    lambo_hud_blue_bar_removed(rdram, &context);
    require(context.r2 == 1, "enabled must report the strip as removed");
    lambo::config::hide_bar = false;
    lambo_hud_blue_bar_removed(rdram, &context);
    require(context.r2 == 0, "disabling must restore the next frame's strip");
    for (bool on : {false, true}) {
        lambo::config::show_tires = on;
        lambo_get_tire_display(rdram, &context);
        require(context.r2 == static_cast<gpr>(on), "the tire display query must follow the setting");
    }
    for (int style = 0; style < HUD_STYLE_COUNT; ++style) {
        lambo::config::chosen_style = style;
        lambo::hud::native_ready = false;
        lambo_hud_style(rdram, &context);
        require(context.r2 == HUD_STYLE_ORIGINAL, "without a native frontend the game must keep its HUD");
        lambo::hud::native_ready = true;
        lambo_hud_style(rdram, &context);
        require(context.r2 == static_cast<gpr>(style), "the HUD style must follow the setting");
    }
    require(memory == before, "the setting queries must not write guest memory");

    for (int request = 0; request < HUD_ANCHOR_COUNT; ++request) {
        context.r4 = request;
        lambo_hud_anchor(rdram, &context);
        require(requests.size() == static_cast<size_t>(request) + 1 && requests.back() == request,
                "each request must reach exactly its own native");
        require(seen_rdram == rdram, "natives must receive the guest memory base");
    }
    for (int64_t unknown : {int64_t{-1}, int64_t{HUD_ANCHOR_COUNT}, int64_t{0x7fffffff},
                            static_cast<int64_t>(static_cast<int32_t>(0x80000000u))}) {
        context.r4 = static_cast<gpr>(unknown);
        lambo_hud_anchor(rdram, &context);
    }
    require(requests.size() == HUD_ANCHOR_COUNT, "unknown requests must be ignored");
    require(memory == before, "the request switch itself must not write guest memory");
}
