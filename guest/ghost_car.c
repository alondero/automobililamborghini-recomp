#include "game_flow.h"
#include "object_lists.h"
#include "ghost_car.h"

#ifndef LAMBO_GUEST_VANILLA
/* The object number, or -1. In the port's race storage, so a save state keeps it. */
#define ghost_object S16_AT(0x809015c8u)

#define GFX(word0, word1) do { \
        u32 *command_ = (u32 *)display_list_cursor; \
        display_list_cursor = (u32)(command_ + 2); \
        command_[0] = (u32)(word0); \
        command_[1] = (u32)(word1); \
    } while (0)

static void leave_object_list(s16 object) {
    static_tail = vehicles[object].previous_object;
    if (static_tail != NONE) vehicles[static_tail].next_object = NONE;
    vehicles[object].previous_object = NONE;
    vehicles[object].next_object = NONE;
}

void add_ghost_car(void) {
    const s32 kind = lambo_ghost(GHOST_CATEGORY, NONE);
    ghost_object = NONE;
    if (kind < 0) return;
    ghost_object = (s16)spawn_object((u32)lambo_ghost(GHOST_BODY, NONE), OBJECT_FIXED | CAR_IN_RACE, 0, kind,
                                     (u32)lambo_ghost(GHOST_TEXTURE, NONE), NONE, 0.0f, 0.0f, 0.0f, 0, 0, 0);
    if (ghost_object != NONE) leave_object_list(ghost_object);
}

/* The model blends by the opacity of the fog colour, which nothing else uses. */
static void set_opacity(s32 opacity) {
    GFX(PIPE_SYNC, 0);
    GFX(SET_FOG_COLOR, ((u32)fog_red << 24) | ((u32)fog_green << 16) | ((u32)fog_blue << 8) | (u32)opacity);
}

void draw_ghost_car(void) {
    s32 opacity;
    if (ghost_object < 0) return;
    opacity = lambo_ghost(GHOST_POSE, ghost_object);
    if (opacity <= 0) return;
    set_opacity(opacity);
    draw_scene(ghost_object);
    set_opacity(255);
}
#endif
