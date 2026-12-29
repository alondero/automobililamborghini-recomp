#ifndef LAMBO_GUEST_ROM_RANGES_H
#define LAMBO_GUEST_ROM_RANGES_H

#include "types.h"

/* The parts of the ROM that load_from_rom copies whole, and where they go. The
 * menu's data and the race's data share one place, so only one is there. */
#define SHARED_ASSETS_ROM 0x908d0u              /* tables, pictures and fonts; stays loaded */
#define SHARED_ASSETS 0x8011eee0u
#define STRINGS_ROM 0xd8fc0u                    /* follows them in the ROM: texts and pictures of race and menu */
#define STRINGS 0x80179860u
#define MENU_DATA_ROM 0x149610u                 /* menu tables, models and pictures */
#define RACE_DATA_ROM 0x159180u                 /* pit crew, gauges and engine sounds */
#define RACE_DATA_ROM_END 0x17ef80u
#define MENU_OR_RACE_DATA 0x801e9eb0u
#define menu_text ((const u32 *)MENU_OR_RACE_DATA)      /* texts of the menus, by number */

#define EFFECT_BANK_ROM 0x2fa130u               /* sound effects */
#define EFFECT_SAMPLES_ROM 0x2fca70u

void load_from_rom(u32 source, u32 target, u32 size);

#endif
