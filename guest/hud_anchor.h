#ifndef LAMBO_GUEST_HUD_ANCHOR_H
#define LAMBO_GUEST_HUD_ANCHOR_H

/* Presentation requests the guest HUD dispatcher sends to the host through
 * lambo_hud_anchor(). Shared by guest/hud_dispatch.c and the host wrapper so
 * both sides agree on the values. Each request maps to one host function in
 * src/lambo_hud_widescreen.c; see docs/hud-dispatch-source.md. */
enum hud_anchor {
    HUD_ANCHOR_SPLIT_WIDE_END = 0,
    HUD_ANCHOR_PIN_LEFT = 1,
    HUD_ANCHOR_PIN_RIGHT = 2,
    HUD_ANCHOR_PIN_RESET = 3,
    HUD_ANCHOR_MINIMAP_PIN = 4,
    HUD_ANCHOR_MINIMAP_PIN_2P = 5,
    HUD_ANCHOR_MINIMAP_RESET = 6,
    HUD_ANCHOR_QUAD_TEXT_BEGIN = 7,
    HUD_ANCHOR_QUAD_LEFT = 8,
    HUD_ANCHOR_QUAD_RIGHT = 9,
    HUD_ANCHOR_QUAD_QUARTER_LEFT = 10,
    HUD_ANCHOR_QUAD_QUARTER_RIGHT = 11,
    HUD_ANCHOR_QUAD_NONE = 12,
    HUD_ANCHOR_QUAD_PANEL_PIN = 13,
    HUD_ANCHOR_QUAD_PANEL_RESET = 14,
    HUD_ANCHOR_QUAD_TEXT_END = 15,
    HUD_ANCHOR_COUNT = 16
};

#endif
