#include "menu_input.h"
#include "object_lists.h"
#include "race_world.h"
#include "rom_ranges.h"

/* Recovered USA menu scene setup, runtime 0x80037DA4..0x80037FD8 (ROM
 * 0x389A4..0x38BD8). The four menu entry points call it on the game thread. It
 * loads the menu's data, empties the object pools and places the menu camera.
 * Evidence and contracts: docs/race-helpers-source.md. */

typedef struct {
    u32 rom_start, rom_end, target;
} MenuData;
static const MenuData menu_strings = {STRINGS_ROM, MENU_DATA_ROM, STRINGS};
static const MenuData menu_models = {MENU_DATA_ROM, RACE_DATA_ROM, MENU_OR_RACE_DATA};

void set_menu_picture_format(void);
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
    race_phase = PHASE_MENUS;
    task_view = 0;
    reset_scene_pools();
    fade_level = 0;
    fade_step = 16;
    fade_delay = 15;
    for (s32 i = 3; i >= 0; --i) light_vector[i] = 1;
    shared_pads = 0;
    menu_state.typing = 0;
    sky_heading = 0.0f;
    menu_screen_step = 0;
    menu_highlight_step = 0;
    menu_highlight = 0;
    menu_state.transition = 0;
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
    unused_800ce770 = 0;
    menu_next_item = 0;
    menu_depth = 0;
    menu_screen = 0;
    menu_next = -1;
    menu_state.title_timer = 300;
    menu_state.shown_left = 52;
    menu_state.shown_top = 96;
    menu_state.shown_right = 268;
    menu_state.shown_bottom = 128;
}
