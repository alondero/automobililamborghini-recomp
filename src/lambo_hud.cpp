#include "lambo_config.h"
#include "lambo_guest_calls.h"
#include "lambo_hud_style.h"
#include "../guest/hud_anchor.h"

// Host side of the presentation seams called by guest/hud_dispatch.c, the
// source replacement for the USA 2D dispatcher func_80050860. All run
// synchronously on the game thread. See docs/hud-dispatch-source.md.
extern "C" {
void lambo_ws_split_wide_end(uint8_t*);
void lambo_ws_pin_left(uint8_t*);
void lambo_ws_pin_right(uint8_t*);
void lambo_ws_pin_reset(uint8_t*);
void lambo_ws_minimap_pin(uint8_t*);
void lambo_ws_minimap_pin_2p(uint8_t*);
void lambo_ws_minimap_reset(uint8_t*);
void lambo_ws_quad_text_begin(uint8_t*);
void lambo_ws_quad_left(uint8_t*);
void lambo_ws_quad_right(uint8_t*);
void lambo_ws_quad_quarter_left(uint8_t*);
void lambo_ws_quad_quarter_right(uint8_t*);
void lambo_ws_quad_none(uint8_t*);
void lambo_ws_quad_panel_pin(uint8_t*);
void lambo_ws_quad_panel_reset(uint8_t*);
void lambo_ws_quad_text_end(uint8_t*);
}

// One enum hud_anchor request in a0. The natives append extended display-list
// commands through the game's cursor at 0x800A39CC; an unknown request is
// ignored so a newer guest cannot run an arbitrary host path.
extern "C" void lambo_hud_anchor(uint8_t* rdram, recomp_context* ctx) {
    switch (static_cast<int32_t>(ctx->r4)) {
    case HUD_ANCHOR_SPLIT_WIDE_END: lambo_ws_split_wide_end(rdram); break;
    case HUD_ANCHOR_PIN_LEFT: lambo_ws_pin_left(rdram); break;
    case HUD_ANCHOR_PIN_RIGHT: lambo_ws_pin_right(rdram); break;
    case HUD_ANCHOR_PIN_RESET: lambo_ws_pin_reset(rdram); break;
    case HUD_ANCHOR_MINIMAP_PIN: lambo_ws_minimap_pin(rdram); break;
    case HUD_ANCHOR_MINIMAP_PIN_2P: lambo_ws_minimap_pin_2p(rdram); break;
    case HUD_ANCHOR_MINIMAP_RESET: lambo_ws_minimap_reset(rdram); break;
    case HUD_ANCHOR_QUAD_TEXT_BEGIN: lambo_ws_quad_text_begin(rdram); break;
    case HUD_ANCHOR_QUAD_LEFT: lambo_ws_quad_left(rdram); break;
    case HUD_ANCHOR_QUAD_RIGHT: lambo_ws_quad_right(rdram); break;
    case HUD_ANCHOR_QUAD_QUARTER_LEFT: lambo_ws_quad_quarter_left(rdram); break;
    case HUD_ANCHOR_QUAD_QUARTER_RIGHT: lambo_ws_quad_quarter_right(rdram); break;
    case HUD_ANCHOR_QUAD_NONE: lambo_ws_quad_none(rdram); break;
    case HUD_ANCHOR_QUAD_PANEL_PIN: lambo_ws_quad_panel_pin(rdram); break;
    case HUD_ANCHOR_QUAD_PANEL_RESET: lambo_ws_quad_panel_reset(rdram); break;
    case HUD_ANCHOR_QUAD_TEXT_END: lambo_ws_quad_text_end(rdram); break;
    default: break;
    }
}

// Returns 1 in v0 when the decorative blue strip is disabled. The guest then
// turns its own G_DL call to 0x80167170 into G_SPNOOP, keeping the cursor and
// neighbouring commands. Each frame asks again, so disabling restores it.
extern "C" void lambo_hud_blue_bar_removed(uint8_t*, recomp_context* ctx) {
    ctx->r2 = lambo::config::remove_blue_hud_bar() ? 1 : 0;
}

// One enum hud_style in v0, asked at the end of every race frame but the demo's. Any
// style but the original makes the guest drop its own 2D commands.
extern "C" void lambo_hud_style(uint8_t*, recomp_context* ctx) {
    ctx->r2 = static_cast<gpr>(lambo::hud::style());
}

// Returns 1 in v0 when the tire display is on. guest/tire_display.c asks each
// frame and draws it; see docs/tire-display.md.
extern "C" void lambo_get_tire_display(uint8_t*, recomp_context* ctx) {
    ctx->r2 = lambo::config::tire_display() ? 1 : 0;
}
