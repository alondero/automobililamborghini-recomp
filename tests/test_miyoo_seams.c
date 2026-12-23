/* The host calls of guest/ as the Miyoo port answers them (miyoo/hh/hh_enhance.c), and the tags they put in a display
 * list for the in-between pictures. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "recomp.h"
#include "lambo_guest_calls.h"
#include "hh_enhance.h"
#include "hh_interp.h"
#include "hh_xram.h"
#include "../guest/flow_seam.h"

#define LIST 0x80100000u
#define CURSOR 0x800A39CCu
static recomp_context ctx;
static int idles;
static uint8_t rom[0x90000];
const uint8_t *hh_rom = rom;
void hh_lambo_main_loop_idle(void) { idles++; }

static uint32_t call(void (*seam)(uint8_t *, recomp_context *), uint32_t a0, uint32_t a1)
{
    ctx.r4 = a0; ctx.r5 = a1; ctx.r2 = 0xDEAD;
    seam((uint8_t *)(uintptr_t)HH_RDRAM, &ctx);
    return ctx.r2;
}
static void wrf(uint32_t a, float f) { uint32_t u; memcpy(&u, &f, 4); hh_wr32(a, u); }
static float rdf(uint32_t a) { const uint32_t u = hh_rd32(a); float f; memcpy(&f, &u, 4); return f; }
static void begin_list(uint32_t list) { hh_wr32(CURSOR, list); }
static uint32_t taken(uint32_t *at) /* the next tag of the list */
{
    const uint32_t first = hh_rd32(*at), w1 = hh_rd32(*at + 4);
    assert(first == HH_INTERP_COMMAND && HH_INTERP_IS_TAG(w1));
    *at += 8;
    return w1 & 0xFFFFu;
}
static void publish(uint32_t list) { hh_wr32(0x80120030u, list); call(lambo_task_publish, 0x80120000u, 0); }

int main(void)
{
    uint32_t at;
    assert(mmap((void *)(uintptr_t)HH_RDRAM, HH_RDRAM_SIZE, PROT_READ | PROT_WRITE,
                MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == (void *)(uintptr_t)HH_RDRAM);
    unsetenv("LAMBO_FPS60"); unsetenv("LAMBO_DRAW_DISTANCE"); unsetenv("LAMBO_RACE_CARS");

    /* the game as it was */
    assert(call(lambo_vehicle_input, 0, 0) == 0 && call(lambo_vehicle_input, 0, 2) == 4);
    assert(call(lambo_scene_scenery, 0, 0) == 0 && call(lambo_scene_scenery, 1, 0) == 1);
    assert(call(lambo_scene_object_distance, 77, 0) == 77);
    assert(call(lambo_scene_row_entry, (uint32_t)-1, 0) == (uint32_t)-1 && call(lambo_scene_row_more, 1, 10) == 1);
    assert(call(lambo_scene_drawn_slot, 30, 0) == 30 && call(lambo_race_grid_slot, 2, 9) == 9);
    assert(call(lambo_get_map_percent, 0, 0) == 100 && call(lambo_race_roster, 0, 0) == 0);
    call(lambo_get_menu_stick_sensitivity, 0, 0); assert(ctx.f0.d == 1.0);
    ctx.f12.fl = 40.0f; call(lambo_flow_fov, 0, 0); assert(ctx.f0.fl == 40.0f);
    call(lambo_main_loop_wait, 0, 0); assert(idles == 1);
    assert(call(lambo_frame_begin, 0, 0) == 0);
    hh_wr16(0x800CE6ACu, 7); hh_wr16(0x80098270u, 1); assert(call(lambo_frame_begin, 0, 0) == 1);
    hh_wr16(0x80098270u, 0); assert(call(lambo_frame_begin, 0, 0) == 0);

    /* without the option a list is byte for byte the game's */
    begin_list(LIST);
    call(lambo_emitter_begin, 0x8000F6D8u, 0); call(lambo_emitter_end, 0x8000F6D8u, 0);
    call(lambo_scene_object_begin, 3, 0); call(lambo_scene_end, 0, 0); publish(LIST);
    assert(hh_rd32(CURSOR) == LIST && !hh_enhance_list_tagged(LIST));

    rom[0x89BD0] = 0x47; rom[0x89BD1] = 0x56; rom[0x89BD2] = 0xD8; /* 55000.0f, the first radius */
    /* the far plane follows the draw distance, and is the game's own again at 1 */
    call(lambo_scene_visibility_begin, 0, 0); assert(rdf(0x8008D6E0u) == 550.0f && rdf(0x80088FD0u) == 55000.0f);
    setenv("LAMBO_DRAW_DISTANCE", "1.5", 1); hh_enhance_reload();
    call(lambo_scene_visibility_begin, 0, 0); assert(rdf(0x8008D6E0u) == 825.0f && rdf(0x80088FD0u) == 82500.0f);
    setenv("LAMBO_DRAW_DISTANCE", "0", 1); hh_enhance_reload();
    call(lambo_scene_visibility_begin, 0, 0); assert(rdf(0x8008D6E0u) == 2200.0f && rdf(0x80088FD0u) == 1e9f);
    setenv("LAMBO_DRAW_DISTANCE", "1", 1); hh_enhance_reload();
    call(lambo_scene_visibility_begin, 0, 0); assert(rdf(0x8008D6E0u) == 550.0f && rdf(0x80088FD0u) == 55000.0f);

    setenv("LAMBO_FPS60", "1", 1);
    hh_enhance_reload();
    hh_wr16(0x80910000u, 0x200);               /* the track root */
    hh_wr16(0x800CE6A6u, 1);                   /* the second player's view */
    wrf(0x80900604u, 5000.0f); wrf(0x80900804u, 100.0f); wrf(0x80900C04u, 1.0f);
    begin_list(at = LIST);
    call(lambo_emitter_begin, 0x80001234u, 0);  /* another emitter */
    assert(hh_rd32(CURSOR) == LIST);
    call(lambo_emitter_begin, 0x8000F6D8u, 0); call(lambo_emitter_end, 0x8000F6D8u, 0);
    call(lambo_scene_object_begin, 0, 0); call(lambo_scene_object_begin, 3, 0); call(lambo_scene_end, 0, 0);
    publish(LIST);
    assert(taken(&at) == HH_INTERP_CUT && taken(&at) == HH_INTERP_SKY(1) && taken(&at) == HH_INTERP_NONE);
    assert(taken(&at) == HH_INTERP_NONE && taken(&at) == HH_INTERP_OBJECT(1, 3) && taken(&at) == HH_INTERP_NONE);
    assert(at == hh_rd32(CURSOR) && hh_enhance_list_tagged(LIST) && hh_enhance_list_tagged(LIST & 0x1FFFFFFFu));

    wrf(0x80900604u, 5050.0f);                  /* 15 m/s: no cut */
    begin_list(at = LIST + 0x1000);
    call(lambo_emitter_begin, 0x8000F6D8u, 0); publish(LIST + 0x1000);
    assert(taken(&at) == HH_INTERP_SKY(1) && hh_enhance_list_tagged(LIST) && hh_enhance_list_tagged(LIST + 0x1000));
    begin_list(at = LIST);                      /* turned round */
    wrf(0x80900C04u, -1.0f);
    call(lambo_emitter_begin, 0x8000F6D8u, 0); publish(LIST);
    assert(taken(&at) == HH_INTERP_CUT);

    begin_list(LIST);                           /* a menu's scene has no sky */
    call(lambo_scene_object_begin, 3, 0); call(lambo_scene_end, 0, 0); publish(LIST);
    assert(hh_rd32(CURSOR) == LIST && !hh_enhance_list_tagged(LIST) && hh_enhance_list_tagged(LIST + 0x1000));

    call(lambo_flow_seam, FLOW_SEAM_RACE_RESTART, 0);
    puts("miyoo seams: ok");
    return 0;
}
