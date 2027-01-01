// USA menu screens parity against their generated ROM oracle.
#include "race_core_parity.h"
using namespace parity;

extern "C" void func_80038D6C(uint8_t*, recomp_context*);
extern "C" void func_80038D6C_reference(uint8_t*, recomp_context*);

constexpr uint32_t kState = 0x80098560u, kText = 0x801797e0u;

static int pak_automatic;
static unsigned load_save_calls;

static void write_text(uint8_t* rdram, const char* text) {
    uint32_t i = 0;
    do byte(rdram, kText + i, text[i]);
    while (text[i++] != 0);
}

// The host functions that the generated body used for fields of more than six
// cars, frozen as they were before guest/menu_screens.c took the tables over.
extern "C" void lambo_field_rank_text(uint8_t* rdram, int rank, int) {
    char text[16];
    std::snprintf(text, sizeof(text), "%d", rank);
    write_text(rdram, text);
}
extern "C" void lambo_showroom(uint8_t*, recomp_context* ctx) { ctx->f0.fl = 0; }     // as the original
extern "C" void lambo_car_paint(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }
extern "C" void lambo_is_pak_automatic(uint8_t*, recomp_context* ctx) { ctx->r2 = pak_automatic; }
extern "C" void load_save_records(uint8_t* rdram, recomp_context*) {
    ++load_save_calls;
    half(rdram, 0x800985f2u, 0);
    half(rdram, kState + 2, 1);
}
extern "C" void lambo_field_standings(uint8_t* rdram, recomp_context* ctx, int column) {
    const int count = get_half(rdram, 0x800ce7ac);
    if (count <= 6) return;
    if (column == 4) {
        if (count <= 8) return;
        write_text(rdram, "POS NAME    P POS NAME    P");
        ctx->r4 = address(kText);
        ctx->r5 = 48;
        return;
    }
    const int rank = get_half(rdram, 0x800986c8);
    ctx->r6 = 94 + ((rank - 1) % 8) * 11;
    if (count <= 8) return;
    ctx->r5 = (rank > 8 ? 112 : 0) + (column == 0 ? 60 : column == 1 ? 148 : 76);
    if (column == 3) {
        char name[16];
        std::snprintf(name, sizeof(name), "CPU %d", get_half(rdram, 0x800ce6aa) - 1);
        write_text(rdram, name);
        ctx->r4 = address(kText);
    } else if (column == 2) {
        char name[8]{};
        for (int i = 0; i < 7; ++i) {
            name[i] = static_cast<char>(MEM_BU(i, ctx->r4));
            if (name[i] == 0) break;
        }
        write_text(rdram, name);
        ctx->r4 = address(kText);
    }
}

#define SERVICE(symbol) extern "C" void symbol(uint8_t* rdram, recomp_context* ctx)
#define PLAIN_SERVICE(symbol, name) SERVICE(symbol) { (void)ctx; record(name, rdram, {}); }
#define REGISTERS low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)

PLAIN_SERVICE(func_80038110, "save lighting")
// Only the showroom builds matrices here, and it is closed.
SERVICE(func_80075500) { (void)rdram; (void)ctx; std::abort(); }
SERVICE(func_80076338) { (void)rdram; (void)ctx; std::abort(); }
SERVICE(func_80075278) { (void)rdram; (void)ctx; std::abort(); }
PLAIN_SERVICE(func_8004384C, "3d view")
PLAIN_SERVICE(func_800486D8, "panel")
PLAIN_SERVICE(func_8004DDE8, "save screens")
// The port's option screens: claims exactly its own ids.
SERVICE(native_options_frame) {
    record("port screen", rdram, {});
    const int screen = get_half(rdram, kState);
    ctx->r2 = screen >= 32 && screen < 38;
}
// Items run menu input, which can start a transition or move the selection.
SERVICE(func_80042270) {
    (void)ctx;
    record("items", rdram, {});
    if (reply(12) == 0) half(rdram, kState + 2, 3);
    if (reply(9) == 1) half(rdram, kState + 0x2e, 1);
    if (reply(11) == 2) half(rdram, kState + 0x5c, 13);
}
SERVICE(func_8004FBDC) {
    (void)ctx;
    record("find save device", rdram, {});
    const int state = get_word(rdram, 0x800a2d00);
    half(rdram, 0x800a3a50, (state & 0x6) != 0);
    half(rdram, 0x800a3a54, (state & 0x60) != 0);
    half(rdram, 0x800a3a56, (state & 0x600) == 0);
}
SERVICE(func_8003CD84) {
    (void)ctx;
    record("open screen", rdram, {});
    if (reply(3) == 0) half(rdram, 0x800985f2, static_cast<int>(reply(8)));
}
SERVICE(func_800454DC) {
    record("logo", rdram, {REGISTERS, stacked(rdram, ctx, 0x10), stacked(rdram, ctx, 0x14),
                           stacked(rdram, ctx, 0x18), stacked(rdram, ctx, 0x1c)});
}
SERVICE(func_80049024) { record("plain area", rdram, {REGISTERS}); }
SERVICE(func_80049894) { record("sunken area", rdram, {REGISTERS}); }
SERVICE(func_80044E2C) { record("circuit", rdram, {REGISTERS, stacked(rdram, ctx, 0x10)}); }
// The chrome font leaves the position of each glyph behind.
SERVICE(func_8004CCB4) {
    record("chrome text", rdram, {REGISTERS});
    for (uint32_t i = 0; i < 20; ++i) half(rdram, 0x8016f650u + i * 2, static_cast<int>(20 + i * 14 + reply(9)));
}
SERVICE(func_8004D468) { record("small text", rdram, {REGISTERS}); }
SERVICE(func_8004C070) { record("large text", rdram, {REGISTERS, stacked(rdram, ctx, 0x10)}); }
SERVICE(func_8005464C) {
    record("format time", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    char text[16];
    std::snprintf(text, sizeof(text), "%u", reply(100000));
    write_text(rdram, text);
}
SERVICE(func_8004DB08) {
    record("format number", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    char text[16];
    std::snprintf(text, sizeof(text), "%u", reply(1000));
    write_text(rdram, text);
}
SERVICE(func_80041C14) { record("player result", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)}); }
SERVICE(func_80041E04) { record("victory code", rdram, {REGISTERS, stacked(rdram, ctx, 0x10)}); }
SERVICE(func_8000A6C0) { record("draw object", rdram, {low(ctx->r4)}); }

static void deal(uint8_t* rdram, Random& random, uint32_t first, uint32_t stride, int count) {
    int values[17];
    for (int i = 1; i <= 16; ++i) values[i] = i;
    for (int i = count; i > 1; --i) std::swap(values[i], values[random.between(1, i)]);
    if (random.chance(5)) values[random.between(1, 6)] = 0;  // a place that nobody holds
    for (int i = 1; i <= 16; ++i) half(rdram, first + static_cast<uint32_t>(i) * stride, values[i]);
}

static std::vector<uint32_t> configure(uint8_t* rdram, Random& random, unsigned index) {
    pattern_tables(rdram);
    static const int screens[] = {0,  0,  0,  0,  -1, 1,  2,  3,  4,  5,  6,  7,  7,  7,  7,  7,  8,
                                  9,  10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 21, 22, 23, 24,
                                  25, 25, 25, 26, 26, 26, 27, 28, 29, 29, 30, 31, 32, 36, 37};
    const int screen = screens[index % std::size(screens)];
    for (uint32_t i = 0; i < 0xa0; i += 2) half(rdram, kState + i, random.between(-400, 400));
    half(rdram, kState, screen);
    half(rdram, kState + 0x02, random.chance(90) ? screen : 3);
    half(rdram, kState + 0x2e, random.between(0, 3));
    half(rdram, kState + 0x30, random.chance(75) ? random.between(195, 255) : random.between(0, 255));
    half(rdram, kState + 0x32, random.between(10, 255));
    half(rdram, kState + 0x34, random.pick({0, 10, 128, 250, 256}));
    half(rdram, kState + 0x36, random.pick({0, 0, 0, 16, -16}));
    half(rdram, kState + 0x38, random.pick({0, 8, -8, 40}));
    half(rdram, kState + 0x3a, random.pick({0, 0, 12, -12}));
    half(rdram, kState + 0x4c, random.pick({0, 1, 2, 2, 50, 50, 50}));
    half(rdram, kState + 0x52, random.between(0, 300));
    half(rdram, kState + 0x54, random.between(100, 175));
    half(rdram, kState + 0x5c, random.between(0, 14));
    half(rdram, 0x800985d0, random.between(1, 4));
    floating(rdram, 0x800985d4, random.chance(50) ? random.range(0, 360) : random.range(358, 361));
    half(rdram, 0x800985d8, random.chance(95) ? static_cast<int>((index / 49 * 7 + index) % 30) : random.pick({30, 99, -1}));
    for (uint32_t i = 0; i < 5; ++i) half(rdram, 0x800985e0u + i * 2, random.pick({0, 1, 2, 30}));

    // Pads and the title screen's timers.
    half(rdram, 0x800a2d08, random.pick({0, 0, 255, 255, 255, 100}));
    word(rdram, 0x800a2d00, random.next());
    byte(rdram, 0x800a39d8, random.chance(15) ? random.pick({0, 2, 14}) : random.pick({1, 3, 7, 15}));
    half(rdram, 0x800a39da, random.chance(70) ? -1 : random.between(0, 3));
    for (uint32_t i = 0; i < 4; ++i) {
        half(rdram, 0x800a39f8u + i * 2, static_cast<int>(random.next()));
        half(rdram, 0x800a3a00u + i * 2, static_cast<int>(random.next()));
        half(rdram, 0x800a3a10u + i * 2, random.chance(70) ? 1 : 0);
    }
    word(rdram, 0x800a39cc, 0x80300000u);
    half(rdram, 0x800ce774, random.between(0, 5));
    half(rdram, 0x800ce778, random.between(0, 19));

    // Race and championship state.
    const int players = random.between(1, 4);
    const int cars = random.chance(4) ? 0 : players == 1 ? random.pick({2, 6, 6, 7, 8, 9, 12, 16}) : random.between(players, 6);
    half(rdram, 0x800ce6a4, players);
    half(rdram, 0x800ce6a6, random.between(1, 4));
    half(rdram, 0x800ce7ac, cars);
    half(rdram, 0x800ce79c, random.between(0, 1));
    half(rdram, 0x800ce6b6, random.pick({3, 6, 12}));
    half(rdram, 0x800ce6b8, random.chance(30));
    half(rdram, 0x800ce6ba, random.pick({0, 1, 1, 2, 4, 9, 13}));
    for (uint32_t i = 0; i < 0x80; i += 2) half(rdram, 0x800ce6c0u + i, static_cast<int>(i / 2 % 6));
    for (uint32_t i = 0; i < 5; ++i) half(rdram, 0x800ce7e6u + i * 2, random.between(0, 7));
    deal(rdram, random, kRacers + 6, kRacerStride, cars);
    deal(rdram, random, 0x80901300u, 2, cars);
    for (uint32_t i = 0; i < 17; ++i) {
        const uint32_t car = (i * 5 + index) % 64;
        half(rdram, 0x80901200u + i * 2, random.between(0, 160));
        half(rdram, kBodyMap + i * 2, static_cast<int>(car));
        half(rdram, vehicle(car) + 0x0e, static_cast<int>(i) <= players ? static_cast<int>(i) : static_cast<int>(i) + 4);
        half(rdram, vehicle(car) + 0x12, random.between(0, 15));
    }
    for (uint32_t i = 0; i < 0x200; i += 2) half(rdram, 0x80098cd8u + i, random.pick({0, 5, 59, 60, 99}));
    for (uint32_t i = 0; i < 8; ++i) half(rdram, 0x801ea164u + i * 2, random.between(0, 9));

    // Strings, saved names and records, glyph widths.
    for (uint32_t i = 0; i < 109; ++i) word(rdram, 0x801e9fb0u + i * 4, 0x80230000u + i * 0x20);
    for (uint32_t i = 0; i < 0x700; i += 4) word(rdram, 0x800a4160u + i, 0x41424344u + i * 0x01000193u);
    for (uint32_t i = 1; i < 5; ++i)
        byte(rdram, 0x800a4819u + i * 13 + static_cast<uint32_t>(random.pick({0, 3, 6, 7, 11})), 0);
    for (uint32_t i = 0; i < 100; ++i) half(rdram, 0x8015da8au + i * 2, static_cast<int>(4 + i % 13));

    // Car models and the two scene objects that show them.
    for (uint32_t i = 0; i < 8; ++i) {
        const uint32_t model = 0x8013d490u + i * 0x18, wheels = 0x80280000u + i * 0x100;
        word(rdram, model + 8, wheels);
        word(rdram, model + 0x10, 0x80290000u + i);
        word(rdram, model + 0x14, 0x80291000u + i);
        for (uint32_t j = 0; j < 0x80; j += 2) half(rdram, wheels + j, static_cast<int>(random.next()));
    }
    const uint32_t car = random.below(20), shadow = 20 + random.below(20), other = 40 + random.below(20);
    half(rdram, 0x800a5ee0, static_cast<int>(car));
    half(rdram, 0x800a5ee2, static_cast<int>(shadow));
    half(rdram, vehicle(shadow) + 6, static_cast<int>(other));
    half(rdram, vehicle(car) + 0x5a, static_cast<int>(other));
    half(rdram, vehicle(car) + 2, random.between(0, 15));
    half(rdram, vehicle(other) + 2, random.between(16, 31));
    half(rdram, vehicle(car) + 0x50, random.chance(50) ? random.between(0, 23040) : random.between(22970, 23040));
    for (uint32_t i = 0; i < 32; ++i)
        for (uint32_t j = 0; j < 0x40; j += 2)
            half(rdram, kParts + i * 0x40 + j, j == 2 ? static_cast<int>((i * 5 + 3) % 32) : static_cast<int>(i * 131 + j * 7));
    return {};
}

#ifndef LAMBO_GUEST_VANILLA
// START at the title loads a found save file directly in the port's automatic
// Pak flow instead of opening the load question.
static bool title_loads_automatically(const std::vector<uint8_t>& base) {
    for (int automatic = 0; automatic < 2; ++automatic) {
        std::vector<uint8_t> memory = base;
        uint8_t* rdram = memory.data();
        Random random{0x51f15e5u};
        configure(rdram, random, 0);
        half(rdram, kState, 0);
        half(rdram, kState + 2, 0);
        half(rdram, kState + 0x4c, 2);
        half(rdram, 0x800a2d08, 255);
        byte(rdram, 0x800a39d8, 1);
        half(rdram, 0x800a39da, -1);
        for (uint32_t port = 0; port < 4; ++port) {
            half(rdram, 0x800a39f8u + port * 2, 0);
            half(rdram, 0x800a3a00u + port * 2, port == 0 ? 0x1000 : 0);
        }
        word(rdram, 0x800a2d00u, 0x222);
        pak_automatic = automatic;
        load_save_calls = 0;
        run(func_80038D6C, memory, {}, kNoResult);
        const int next = get_half(rdram, kState + 2);
        if (automatic ? load_save_calls != 1 || next != 1 : load_save_calls != 0 || next != 30) {
            std::cerr << "title START automatic=" << automatic << " load calls=" << load_save_calls
                      << " next screen=" << next << '\n';
            pak_automatic = 0;
            return false;
        }
    }
    pak_automatic = 0;
    return true;
}
#endif

// Every row of a sixteen-car table stays inside the native panel, with a full
// player name beside three-digit points.
static bool tables_fit(const std::vector<uint8_t>& base) {
    for (const int screen : {25, 26}) {
        std::vector<uint8_t> memory = base;
        uint8_t* rdram = memory.data();
        half(rdram, kState, screen);
        half(rdram, kState + 2, screen);
        half(rdram, kState + 0x30, 255);
        half(rdram, kState + 0x2e, 5);
        half(rdram, 0x800ce6a4, 1);
        half(rdram, 0x800ce7ac, 16);
        word(rdram, 0x800a39cc, 0x80300000u);
        for (int i = 1; i <= 16; ++i) {
            const uint32_t channel = static_cast<uint32_t>(i);
            half(rdram, racer(channel) + 6, i);
            half(rdram, 0x80901300u + channel * 2, i);
            half(rdram, kBodyMap + channel * 2, i);
            half(rdram, vehicle(channel) + 0x0e, 1);
            for (uint32_t j = 0; j < 12; ++j) byte(rdram, 0x800a4819u + channel * 13 + j, 'A' + static_cast<int>(j));
        }
        run(func_80038D6C, memory, {}, kNoResult);
        int rows = 0;
        for (const Call& call : calls) {
            if (call.service != "small text" || call.arguments[2] == 80) continue;
            const uint32_t x = call.arguments[1], y = call.arguments[2];
            const bool second = rows / 3 >= 8;
            const bool name = call.arguments[3] == 0;
            if (x < 48 || x > 268 || y < 90 || y + 8 > 180 || (name && x + 7 * 8 > (second ? 248u : 136u))) {
                std::cerr << "table text at " << x << ", " << y << " leaves the panel\n";
                return false;
            }
            ++rows;
        }
        if (rows != 48 || get_half(rdram, 0x800ce7ac) != 16) {
            std::cerr << "sixteen-car table drew " << rows << " texts\n";
            return false;
        }
    }
    return true;
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
#ifndef LAMBO_GUEST_VANILLA
    if (!title_loads_automatically(base)) return 1;
#endif
    if (!tables_fit(base)) return 1;
    return compare("menu screens", func_80038D6C, func_80038D6C_reference, base, 14700, configure,
                   // The car screen is reached only with ids 13 to 17, and a table row only with a
                   // field of at least one car.
                   {0x80038f34u + 1u, 0x80038f40u + 1u, 0x8003b08cu + 1u, 0x8003b448u + 1u});
}
