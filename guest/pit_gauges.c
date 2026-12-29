#include "display_list.h"

/* Recovered USA pit stop gauges, drawn over the pit scene. Game thread.
 *   draw_pit_gauges  runtime 0x80070BE0  the gauge of the current stage
 *   draw_pit_fuel_gauge  runtime 0x8006F068  fuel gauge
 *   draw_pit_tire_gauge  runtime 0x8006E064  tire gauge, one bar for each tire
 * Evidence and contracts: docs/pit-scene-source.md. */

/* State of the pit stop, owned by pit_stop.c. One entry for each player. */
#define of_player(type, address, player) (*(type *)((address) + (player) * sizeof(type)))
#define pit_stage_order(index) (*(const s8 *)(u32)(0x8020fbc0u + (u32)(index)))
#define pit_stage_index(player) of_player(s8, 0x8020fbc8u, player)
#define pit_turns(player) of_player(s32, 0x8020fba0u, player)
#define pit_pressure(player) of_player(s32, 0x8020fc9cu, player)
#define pit_pressure_limit(player) of_player(s32, 0x80229ca8u, player)
#define pit_spill_ticks(player) of_player(s16, 0x80229cb0u, player)
#define pit_fuel(player) of_player(s32, 0x8020fca4u, player)
#define pit_tire_fitted(player, tire) U8_AT(0x8020fb38u + (player) * 4 + (tire))
/* Empty pixels above each bar. pit_wheels.c starts them at 46. */
#define pit_tire_bars(player) ((s8 *)(0x8020fb40u + (player) * 4))

enum { STAGE_WAIT_FOR_FUEL = 1, STAGE_FUEL = 2, STAGE_TIRES = 3 };

/* Places of the gauges with two players, in pixels. */
#define fuel_gauge_y(player) of_player(s32, 0x8020fb18u, player)
#define fuel_gauge_x(player) of_player(s32, 0x8020fb20u, player)
#define tire_gauge_y(player) of_player(s32, 0x8020fb28u, player)
#define tire_gauge_x(player) of_player(s32, 0x8020fb30u, player)

#define PANEL_SIZE 64

/* A picture of 16 or 32 bits a pixel. */
typedef struct {
    u32 address;
    u16 width, height;
    u16 bits;
    u16 mirrored;       /* across, when drawn wider than it is */
} Picture;

static const Picture tire_panel_left = {0x801f6cb8u, 32, 64, 16, 0};
static const Picture tire_panel_right = {0x801f7cc0u, 32, 64, 16, 0};
static const Picture tire_panel_label = {0x801f8cc8u, 32, 8, 16, 0};
static const Picture tire_panel_picture = {0x801f5b38u, 32, 32, 32, 0};
static const Picture tire_bar = {0x801f6b40u, 4, 46, 16, 0};
static const Picture fuel_panel = {0x801f3a20u, 32, 64, 16, 1};
static const Picture fuel_panel_picture = {0x801f4b30u, 32, 32, 32, 0};
static const Picture fuel_label_left = {0x801f8fd8u, 16, 8, 16, 0};
static const Picture fuel_label_right = {0x801f8ed0u, 16, 8, 16, 0};
static const Picture pressure_scale = {0x801f35b8u, 8, 70, 16, 0};
static const Picture pressure_mark = {0x801f4a28u, 16, 8, 16, 0};
static const Picture fuel_bar = {0x801f32d0u, 8, 46, 16, 0};

/* Smallest power of two that holds the size. */
static inline u32 size_bits(u32 size) {
    u32 bits = 0;
    while ((1u << bits) < size) ++bits;
    return bits;
}

/* Loads a picture into texture memory as one block. */
static inline void load_picture(const Picture *picture) {
    const u32 width = picture->width, height = picture->height;
    const u32 format = picture->bits == 32 ? 0x00180000u : 0x00100000u;
    const u32 row_words = width * picture->bits / 64;
    /* Texture memory splits a 32-bit pixel in two halves. */
    const u32 line = width * 16 / 64;
    const u32 wrap = size_bits(height) << 14 | size_bits(width) << 4 | (u32)picture->mirrored << 8;
    draw_command(SET_PICTURE | format, picture->address);
    draw_command(SET_TILE | format, 0x07000000u | wrap);
    load_sync();
    draw_command(LOAD_BLOCK, 0x07000000u | (width * height - 1) << 12 | 2048 / row_words);
    pipe_sync();
    draw_command(SET_TILE | format | line << 9, wrap);
    draw_command(SET_TILE_SIZE, (width - 1) << 14 | (height - 1) << 2);
}

/* Draws the loaded picture from one of its rows down, one texel to a pixel. */
static void draw_loaded(s32 left, s32 top, s32 right, s32 bottom, s32 first_row) {
    draw_command(TEXTURED_RECTANGLE | (((u32)right << 2) & 0xfff) << 12 | (((u32)bottom << 2) & 0xfff),
                 (((u32)left << 2) & 0xfff) << 12 | (((u32)top << 2) & 0xfff));
    draw_command(RECTANGLE_TEXEL, ((u32)first_row << 5) & 0xffff);
    draw_command(RECTANGLE_STEP, ONE_TEXEL_PER_PIXEL);
}

static void draw_picture(const Picture *picture, s32 left, s32 top) {
    load_picture(picture);
    draw_loaded(left, top, left + picture->width, top + picture->height, 0);
}

/* A translucent square of one colour, then the state for the pictures. */
static void draw_panel(s32 x, s32 y, u32 color) {
    pipe_sync();
    set_combine(0xfffdf6fbu);
    draw_command(SET_PRIMITIVE_COLOR, color);
    draw_command(FILL_RECTANGLE | ((u32)(x + PANEL_SIZE) & 0x3ff) << 14 | ((u32)(y + PANEL_SIZE) & 0x3ff) << 2,
                 ((u32)x & 0x3ff) << 14 | ((u32)y & 0x3ff) << 2);
    pipe_sync();
    set_combine(0xfffcf279u);
}

#define BAR_HEIGHT 46       /* pixels of the bars and of the pressure scale */
#define TIRES 4
#define TURNS_PER_TIRE_SET 16

static s32 clamp_to_bar(s32 value) {
    if (value < 0) return 0;
    return value > BAR_HEIGHT ? BAR_HEIGHT : value;
}

/* A bar rises quickly past the target and sinks slowly under it, so it
 * trembles. The bar of a fitted tire fills up. */
static void move_tire_bar(s8 *bar, s32 fitted, s32 target) {
    if (fitted) {
        *bar = (s8)(*bar >= 2 ? *bar - 2 : 0);
        return;
    }
    *bar = (s8)(*bar >= target ? *bar - 2 : *bar + 1);
    *bar = (s8)clamp_to_bar(*bar);
}

__attribute__((noinline, section(".recomp_patch")))
void draw_pit_tire_gauge(s32 player_argument, s32 x_argument, s32 y_argument) {
    const u32 player = (u8)player_argument;
    const s32 x = (s16)x_argument, y = (s16)y_argument;
    draw_panel(x, y, 0xebf29532u);
    draw_picture(&tire_panel_left, x, y);
    draw_picture(&tire_panel_right, x + 32, y);
    draw_picture(&tire_panel_label, x + 32, y + 10);
    draw_picture(&tire_panel_picture, x + 29, y + 23);

    const s32 turned = (s32)((u32)pit_turns(player) * BAR_HEIGHT) / TURNS_PER_TIRE_SET;
    const s32 target = clamp_to_bar(BAR_HEIGHT - turned);
    s8 *const bars = pit_tire_bars(player);
    load_picture(&tire_bar);
    for (s32 i = 0; i < TIRES; ++i) {
        move_tire_bar(&bars[i], pit_tire_fitted(player, i), target);
        const s32 left = x + 9 + i * 5, top = y + 9;
        draw_loaded(left, top + bars[i], left + 2, top + BAR_HEIGHT, bars[i]);
    }
}

#define FUEL_PER_PIXEL_BITS 6

__attribute__((noinline, section(".recomp_patch")))
void draw_pit_fuel_gauge(s32 player_argument, s32 x_argument, s32 y_argument) {
    const u32 player = (u8)player_argument;
    const s32 x = (s16)x_argument, y = (s16)y_argument;
    draw_panel(x, y, 0xbbc07632u);
    load_picture(&fuel_panel);
    draw_loaded(x, y, x + PANEL_SIZE, y + PANEL_SIZE, 0);
    draw_picture(&fuel_panel_picture, x + 16, y + 25);
    draw_picture(&fuel_label_left, x + 5, y + 3);
    draw_picture(&fuel_label_right, x + 43, y + 3);

    /* The scale slides with the highest safe pressure. */
    load_picture(&pressure_scale);
    draw_loaded(x + 10, y + 12, x + 18, y + 12 + BAR_HEIGHT, pit_pressure_limit(player) - 20);
    /* The mark flickers during a spill. */
    if (!(pit_spill_ticks(player) & 1)) draw_picture(&pressure_mark, x + 4, y - pit_pressure(player) + 54);

    const s32 level = pit_fuel(player) >> FUEL_PER_PIXEL_BITS;
    load_picture(&fuel_bar);
    draw_loaded(x + 48, y + 58 - level, x + 54, y + 58, BAR_HEIGHT - level);
}

static s32 pit_stage(u32 player) {
    return pit_stage_order(pit_stage_index(player));
}

/* One player has both gauges at the bottom. With two, the player's side of the
 * screen sets one coordinate. */
__attribute__((noinline, section(".recomp_patch")))
void draw_pit_gauges(s32 player_argument) {
    const u32 player = (u8)player_argument;
    draw_command(RUN_LIST, 0x8020fb48u);
    scratch = (s16)pit_stage(player);
    if (scratch == STAGE_WAIT_FOR_FUEL || scratch == STAGE_FUEL) {
        if (player_count == 1) draw_pit_fuel_gauge((s32)player, 32, 150);
        else if (split_layout == 0) draw_pit_fuel_gauge((s32)player, 220, fuel_gauge_y(player));
        else draw_pit_fuel_gauge((s32)player, fuel_gauge_x(player), 160);
    }
    if (pit_stage(player) == STAGE_TIRES) {
        if (player_count == 1) draw_pit_tire_gauge((s32)player, 220, 150);
        else if (split_layout == 0) draw_pit_tire_gauge((s32)player, 220, tire_gauge_y(player));
        else draw_pit_tire_gauge((s32)player, tire_gauge_x(player), 160);
    }
    pipe_sync();
    set_two_cycles();
}
