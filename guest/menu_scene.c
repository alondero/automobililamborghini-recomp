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

#define light_vector S16S(0x800a3a08u)

void func_80038498(void);
void func_80008E08(u32 rom, u32 target, u32 size);
void func_80011710(void);

static void load(const MenuData *data) {
    func_80008E08(data->rom_start, data->target, data->rom_end - data->rom_start);
}

__attribute__((section(".recomp_patch")))
void func_800389A4(void) {
    func_80038498();
    load(&menu_strings);
    load(&menu_models);
    S16_AT(0x800a39dau) = -1;
    race_phase = -1;
    S16_AT(0x800a2dbeu) = 0;
    func_80011710();
    S16_AT(0x800a2d08u) = 0;
    S16_AT(0x800a2d04u) = 16;
    S16_AT(0x800a2d06u) = 15;
    for (s32 i = 3; i >= 0; --i) light_vector[i] = 1;
    S16_AT(0x800a3a28u) = 0;
    S16_AT(0x800985b0u) = 0;
    F32_AT(0x800a2f8cu) = 0.0f;
    S16_AT(0x80098596u) = 0;
    S16_AT(0x80098598u) = 0;
    S16_AT(0x80098592u) = 0;
    S16_AT(0x80098590u) = 0;
    S16_AT(0x800a39c0u) = 995;      /* fog range */
    S16_AT(0x800a39c2u) = 1000;
    U8_AT(0x800a39c4u) = 15;        /* fog color */
    U8_AT(0x800a39c5u) = 15;
    U8_AT(0x800a39c6u) = 15;
    S16_AT(0x800a2fa0u) = 0;
    F32_AT(0x800a2fa4u) = 1.0f;
    camera_y[1] = 0.0f;
    camera_x[1] = 0.0f;
    camera_z[1] = 5.0f;
    S16_AT(0x800ce770u) = 0;
    S16_AT(0x8009858eu) = 0;
    S16_AT(0x80098564u) = 0;
    S16_AT(0x80098560u) = 0;
    S16_AT(0x80098562u) = -1;
    S16_AT(0x800985acu) = 300;
    S16_AT(0x800985a4u) = 52;
    S16_AT(0x800985a6u) = 96;
    S16_AT(0x800985a8u) = 268;
    S16_AT(0x800985aau) = 128;
}
