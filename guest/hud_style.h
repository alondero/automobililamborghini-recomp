#ifndef LAMBO_GUEST_HUD_STYLE_H
#define LAMBO_GUEST_HUD_STYLE_H

/* Who draws the 2D layer of a race: the answers of lambo_hud_style(). Shared by
 * guest/hud_dispatch.c and the host. In the order of the setting hud_style. */
enum hud_style {
    HUD_STYLE_ORIGINAL = 0,     /* the game */
    HUD_STYLE_MODERN = 1,       /* the host, and the same for the ones below */
    HUD_STYLE_MINIMAL = 2,
    HUD_STYLE_HIDDEN = 3,
    HUD_STYLE_COUNT = 4
};

#endif
