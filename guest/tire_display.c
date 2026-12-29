#include "tire_display.h"
#include "display_list.h"
#include "hud_anchor.h"
#include "host_presentation.h"
#include "host_settings.h"

/* Port addition, not recovered code: a small car seen from above whose four
 * tires change colour as they wear. It only reads the race state. The 2D
 * dispatcher calls it on the game thread, after the HUD and before the pause
 * menu. Colours, places and evidence: docs/tire-display.md. */

/* The share of a new tire's grip at which the game shows its worn-tire notice.
 * The physics has one copy of 0.84 for each kind of wear. */
#define NOTICE_SHARE 0.84f

/* Half pixels from the left and top edge of the panel. */
typedef struct {
    u8 left, top, right, bottom;
} Box;

#define PANEL_WIDTH 26          /* pixels at full size */
/* The video output applies gamma, which lightens colours: 0x06aa14 here is near
 * 0x28d048 on screen. */
#define PANEL_COLOR 0x020201b8u
#define BODY_COLOR 0x97a3b7ffu
#define GLASS_COLOR 0x04060effu

static const Box panel = {0, 0, 52, 84};
/* Nose at the top. The gaps beside the body hold the wheels. */
static const Box body[] = {
    {18, 4, 34, 7}, {15, 7, 37, 14}, {17, 14, 35, 31}, {15, 31, 37, 53}, {17, 53, 35, 73}, {14, 73, 38, 79},
};
static const Box glass[] = {{18, 28, 34, 36}, {20, 50, 32, 55}};
/* Left tire of each axle; the right one is its mirror image. */
static const Box axle_tires[] = {{5, 13, 15, 31}, {4, 53, 15, 73}};

typedef struct {
    s32 left, top;      /* quarter pixels */
    s32 scale;          /* quarter pixels to a pixel of the drawing: 4 is full size */
} Place;

static u32 corner(s32 x, s32 y) { return ((u32)x & 0xfff) << 12 | ((u32)y & 0xfff); }

static void set_color(u32 color) {
    pipe_sync();
    draw_command(SET_PRIMITIVE_COLOR, color);
}

static void fill(const Place *place, Box box) {
    draw_command(FILL_RECTANGLE | corner(place->left + (box.right * place->scale >> 1),
                                      place->top + (box.bottom * place->scale >> 1)),
                 corner(place->left + (box.left * place->scale >> 1),
                        place->top + (box.top * place->scale >> 1)));
}

static u32 mix(u32 from, u32 to, f32 amount) {
    u32 color = 0xff;
    for (s32 shift = 8; shift < 32; shift += 8) {
        const s32 a = (s32)(from >> shift & 0xff), b = (s32)(to >> shift & 0xff);
        color |= (u32)(a + (s32)((f32)(b - a) * amount)) << shift;
    }
    return color;
}

/* Green when new, yellow halfway to the notice, red at the notice, then darker
 * down to the grip that wear cannot go below. */
static u32 tire_color(f32 share, f32 floor) {
    const u32 good = 0x06aa14ffu, used = 0xffc404ffu, worn = 0xff0602ffu, finished = 0x380000ffu;
    const f32 middle = (1.0f + NOTICE_SHARE) * 0.5f;
    if (share >= 1.0f) return good;
    if (share >= middle) return mix(used, good, (share - middle) / (1.0f - middle));
    if (share >= NOTICE_SHARE) return mix(worn, used, (share - NOTICE_SHARE) / (middle - NOTICE_SHARE));
    if (share > floor) return mix(finished, worn, (share - floor) / (NOTICE_SHARE - floor));
    return finished;
}

static void draw_tires(const Place *place, const Vehicle *vehicle) {
    const s32 category = (s16)vehicle->category;
    const f32 floor = tire_floor[race_difficulty];
    for (s32 tire = 0; tire < WHEELS; ++tire) {
        const s32 rear = tire >= 2;
        const f32 fresh = rear ? rear_tire_new(category, race_difficulty) : front_tire_new(category, race_difficulty);
        Box box = axle_tires[rear];
        /* The car faces its own +Z and +X is its left side. The other tire of
         * the axle has the opposite sign, so read the side from the game. */
        if (wheel_offset_x[tire] < 0.0f) {
            const u8 left = box.left;
            box.left = (u8)(panel.right - box.right);
            box.right = (u8)(panel.right - left);
        }
        set_color(tire_color(vehicle->tire_grip[tire] / fresh, floor));
        fill(place, box);
    }
}

/* Room for one display and for all that the frame still adds after it. */
#define LIST_END 0x79c0u        /* scheduler fields, from the start of the task */
#define LIST_RESERVE 0x800u

static void draw_player(s32 channel, s32 center, s32 top, s32 scale, s32 pinned) {
    /* A finished player has no HUD, and a pit stop has its own tire gauge. */
    if (racers[channel].status == RACER_FINISHED || racers[channel].pit_view != 0) return;
    if (display_list_cursor > task_matrices + LIST_END - LIST_RESERVE) return;
    const Place place = {center * 4 - PANEL_WIDTH * scale / 2, top * 4, scale};
    if (pinned) lambo_hud_anchor(HUD_ANCHOR_PIN_RIGHT);
    /* The same state as the panel of the pause menu. */
    pipe_sync();
    set_render_mode(0x0c184240u);
    set_combine(0xfffdf638u);
    set_color(PANEL_COLOR);
    fill(&place, panel);
    set_color(BODY_COLOR);
    for (u32 i = 0; i < sizeof(body) / sizeof(body[0]); ++i) fill(&place, body[i]);
    set_color(GLASS_COLOR);
    for (u32 i = 0; i < sizeof(glass) / sizeof(glass[0]); ++i) fill(&place, glass[i]);
    draw_tires(&place, &vehicles[vehicle_of_channel[channel]]);
    pipe_sync();
    if (pinned) lambo_hud_anchor(HUD_ANCHOR_PIN_RESET);
}

/* Above the rev counter for one player, and between the rank and the speed or
 * at the outer edge of each half for two. More players have no pit stops. */
void draw_tire_display(void) {
    if (pit_stops_enabled == 0 || !lambo_get_tire_display()) return;
    if (player_count == 1) {
        draw_player(1, 259, 104, 4, 1);
    } else if (player_count == 2 && split_layout == 0) {
        draw_player(1, 270, 54, 3, 1);
        draw_player(2, 270, 166, 3, 1);
    } else if (player_count == 2) {
        draw_player(1, 24, 112, 3, 0);
        draw_player(2, 296, 112, 3, 0);
    }
}
