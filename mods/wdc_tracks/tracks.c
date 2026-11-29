/* USA game-thread hooks. While browsing a WDC entry the native cursor stays
 * on Circuit 1, whose context supplies the buffers used by the converter. */
#define HALF(a) (*(volatile short *)(a))
#define HOOK(name) __attribute__((used, retain, section(".recomp_hook." #name)))
#define IMPORT __attribute__((used, weak, noinline, section(".recomp_import.*")))
IMPORT int lambo_log_v1(const char *s) { return 0; }
IMPORT unsigned recomp_get_config_u32(const char *key) { return 0; }
extern void func_8004CCB4(const char *text, int x, int y, int center);

struct edit {
    unsigned char *address;
    unsigned size, write_size;
    const unsigned char *stock, *course;
};
struct course {
    const char *title;
    const struct edit *edits;
    unsigned count;
};
#include "courses.inc"

static int selection; /* zero is native, 1..COURSES follows the last native entry */
static int selected_mode = -1;
static const struct edit *active_map;

static int eligible(void) {
    int players = HALF(0x800CE6A4);
    int mode = HALF(0x800CE6B4);
    return (mode == 0 && players == 1) || (mode == 2 && players >= 1 && players <= 4);
}

static void enter_mode(void) {
    int mode = HALF(0x800CE6B4);
    if (mode != selected_mode) {
        unsigned initial = eligible() ? recomp_get_config_u32("initial_course") : 0;
        selection = initial <= COURSES ? initial : 0;
        selected_mode = mode;
    }
}

static void scroll(int step) {
    enter_mode();
    int cursor = HALF(0x800CE6C0);
    if (!eligible()) {
        selection = 0;
        return;
    }
    if (cursor != 0)
        selection = 0;
    int stock_count = HALF(0x800CE6A4) >= 3 ? 3 : 6;
    int index = selection ? stock_count - 1 + selection : cursor;
    index = (index + step + stock_count + COURSES) % (stock_count + COURSES);
    selection = index >= stock_count ? index - stock_count + 1 : 0;
    /* Original callback takes its normal step immediately after the hook. */
    HALF(0x800CE6C0) = ((selection ? 0 : index) - step + stock_count) % stock_count;
}

HOOK(func_8003E998) void scroll_left(void) { scroll(-1); }
HOOK(func_8003EA34) void scroll_right(void) { scroll(1); }

static int selected(void) {
    enter_mode();
    return eligible() &&
           HALF(0x800CE6C0) == 0 && selection;
}

static int matches(const struct edit *e, const unsigned char *bytes) {
    for (unsigned i = 0; i < e->size; ++i)
        if (e->address[i] != bytes[i]) return 0;
    return 1;
}

static void write_bytes(const struct edit *e, const unsigned char *bytes) {
    for (unsigned i = 0; i < e->write_size; ++i) e->address[i] = bytes[i];
}

/* The native menu map and race HUD both fetch the 80x80 IA4 image
 * through 0x801265B0. Only switch a resident, recognized Circuit 1 map. */
static void change_map(const struct edit *map) {
    if (active_map == map) return;
    if (active_map && matches(active_map, active_map->course))
        write_bytes(active_map, active_map->stock);
    active_map = 0;
    if (map && *(unsigned char *volatile *)0x801265B0 == map->address &&
        matches(map, map->stock)) {
        write_bytes(map, map->course);
        active_map = map;
    }
}

HOOK(func_80044E2C) void draw_course_name(int circuit) {
    if (!selected()) {
        change_map(0);
        return;
    }
    if (circuit != 0) return;
    const struct course *c = &courses[selection - 1];
    change_map(&c->edits[c->count - 1]);
    func_8004CCB4(c->title, 160, 200, 1);
}

/* First DMA call after state 7 publishes the loaded context at 0x80006090.
 * Geometry is reloaded from cartridge. The minimap is resident across races. */
HOOK(func_800674C0) void load_course(unsigned dst, unsigned start, unsigned end) {
    if (HALF(0x800CE6AC) != 7 || start != 0x34cc60 || end != 0x34f980)
        return;
    change_map(0);
    if (!selected() || HALF(0x800CE794) != 0 ||
        *(volatile unsigned *)0x80098238 != STOCK_CONTEXT) return;
    const struct course *c = &courses[selection - 1];
    for (unsigned i = 0; i < c->count; ++i) {
        const struct edit *e = &c->edits[i];
        if (!matches(e, e->stock)) {
            lambo_log_v1("[wdc] Stock course fingerprint mismatch");
            return;
        }
    }
    for (unsigned i = 0; i < c->count; ++i)
        write_bytes(&c->edits[i], c->edits[i].course);
    active_map = &c->edits[c->count - 1];
    lambo_log_v1(c->title);
}
