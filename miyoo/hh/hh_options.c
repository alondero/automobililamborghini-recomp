/* hh_options.c: MENU > OPTIONS, Automobili Lamborghini's rows (kit/platform/miyoo_options.c draws the page).
 *
 * One row per setting: its data/debug.cfg key (hh_card.c sets LAMBO_<KEY> from it at start), the values the page offers,
 * the default, which is always the original game, and a help line. docs/MIYOO.md describes them for players. */
#if defined(MIYOO)
#include <stddef.h>
#include "hh_enhance.h"
#include "hh_plat.h"
#include "miyoo_options.h"

/* The folder of debug.cfg, as hh_card.c reads it; LAMBO_SAVE_DIR moves only the saves. */
const char *miyoo_options_dir(void) { return HH_DEFAULT_SAVE_DIR; }

static void apply(const char *value)
{
    (void)value;
    hh_enhance_reload();
}

const struct miyoo_option miyoo_options[] = {
    { .label = "PICTURE" },
    { .label = "60 FPS", .key = "fps60", MIYOO_OPT_ONOFF, .def = "0", .when = MIYOO_OPT_NOW, .apply = apply,
      .help = "IN-BETWEEN PICTURES IN RACES. DROPS TO 30 WHERE IT IS TOO SLOW" },
    { .label = "DRAW DISTANCE", .key = "draw_distance",
      MIYOO_OPT_VALUES({ "1", "ORIGINAL" }, { "1.5", "FAR" }, { "2", "VERY FAR" }, { "0", "UNLIMITED" }),
      .def = "1", .when = MIYOO_OPT_NOW, .apply = apply,
      .help = "HOW FAR THE TRACK IS DRAWN. FARTHER IS SLOWER" },
    { .label = "RACE" },
    { .label = "CARS PER RACE", .key = "race_cars",
      MIYOO_OPT_VALUES({ "2", "2" }, { "4", "4" }, { "6", "6" }, { "8", "8" }, { "10", "10" }, { "12", "12" },
                       { "14", "14" }, { "16", "16" }),
      .def = "6", .when = MIYOO_OPT_NOW, .help = "FROM THE NEXT NEW RACE. MORE CARS ARE SLOWER" },
};
const int miyoo_options_count = (int)(sizeof(miyoo_options) / sizeof(miyoo_options[0]));
#endif
