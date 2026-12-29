#include "race_world.h"
#include "object_lists.h"

/* Recovered USA menu scene setup, runtime 0x80037DA4..0x80037FD8 (ROM
 * 0x389A4..0x38BD8). The four menu entry points call it on the game thread. It
 * loads the menu's data, empties the object pools and places the menu camera.
 * Evidence and contracts: docs/race-helpers-source.md. */

typedef struct {
    u32 rom_start, rom_end, target;
} MenuData;
static const MenuData menu_strings = {0x000d8fc0u, 0x00149610u, 0x80179860u};
static const MenuData menu_models = {0x00149610u, 0x00159180u, 0x801e9eb0u};

void set_menu_picture_format(void);
void load_from_rom(u32 rom, u32 target, u32 size);
void reset_scene_pools(void);

static void load(const MenuData *data) {
    load_from_rom(data->rom_start, data->target, data->rom_end - data->rom_start);
}

__attribute__((section(".recomp_patch")))
void set_up_menu_scene(void) {
    set_menu_picture_format();
    load(&menu_strings);
    load(&menu_models);
    menu_port = -1;
    race_phase = -1;
    task_view = 0;
    reset_scene_pools();
    fade_level = 0;
    fade_step = 16;
    fade_delay = 15;
    for (s32 i = 3; i >= 0; --i) light_vector[i] = 1;
    shared_pads = 0;
    S16_AT(0x800985b0u) = 0;
    sky_heading = 0.0f;
    menu_screen_step = 0;
    menu_highlight_step = 0;
    menu_highlight = 0;
    S16_AT(0x80098590u) = 0;
    fog_near = 995;      /* fog range */
    fog_far = 1000;
    fog_red = 15;        /* fog color */
    fog_green = 15;
    fog_blue = 15;
    cached_light = 0;
    cached_light_scale = 1.0f;
    camera_y[1] = 0.0f;
    camera_x[1] = 0.0f;
    camera_z[1] = 5.0f;
    S16_AT(0x800ce770u) = 0;
    menu_next_item = 0;
    menu_depth = 0;
    menu_screen = 0;
    menu_next = -1;
    S16_AT(0x800985acu) = 300;
    S16_AT(0x800985a4u) = 52;
    S16_AT(0x800985a6u) = 96;
    S16_AT(0x800985a8u) = 268;
    S16_AT(0x800985aau) = 128;
}
