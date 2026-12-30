// USA Controller Pak menu parity against the generated ROM oracles. The Pak
// file functions are stand-ins with every result they can return, and more.
#include "race_core_parity.h"
using namespace parity;

#define BODIES(X) X(8004EC98) X(8004ED64) X(8004EE54) X(8004EE90) X(8004EEC8) X(8004EF0C) X(8004F5F0) X(8004FBDC) \
    X(8004FE54) X(80050274) X(800506C8) X(80050778)
#define DECLARE(name) PARITY_BODY(func_##name);
BODIES(DECLARE)

constexpr uint32_t kSeed = 0x80301100u, kPort = 0x80110f48u, kSavePort = 0x800985f8u;
constexpr uint32_t kLoaded = 0x800a3a60u, kRecords = 0x800a4160u, kFile = 1792;

static uint32_t digest(const uint8_t* rdram, uint32_t start, uint32_t size) {
    uint32_t hash = 2166136261u;
    for (uint32_t i = 0; i < size; i += 4) hash = (hash ^ static_cast<uint32_t>(MEM_W(0, address(start + i)))) * 16777619u;
    return hash;
}
// Every call sees the ports; the seed varies the replies between cases.
static void service(const char* name, uint8_t* rdram, std::vector<uint32_t> arguments) {
    arguments.push_back(static_cast<uint32_t>(get_word(rdram, kPort)));
    arguments.push_back(static_cast<uint32_t>(get_word(rdram, kSeed)));
    record(name, rdram, arguments);
}
static int one_of(std::initializer_list<int> values) { return values.begin()[reply(static_cast<uint32_t>(values.size()))]; }

static int pak_automatic;
// Forced stand-in replies for the focused port-flow checks; parity keeps the
// shared reply stream above.
constexpr int kUnforced = -99;
static int forced_scan_result = kUnforced, forced_scan_port = kUnforced;
static int forced_find_result = kUnforced, forced_save_result = kUnforced, forced_load_result = kUnforced;

extern "C" {
void lambo_is_pak_automatic(uint8_t*, recomp_context* ctx) { ctx->r2 = pak_automatic; }
void osSetEventMesg_recomp(uint8_t* rdram, recomp_context* ctx) {
    service("event", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
}
void func_8000A520(uint8_t* rdram, recomp_context*) { service("release ports", rdram, {}); }
void func_800383A8(uint8_t* rdram, recomp_context* ctx) {
    service("screen", rdram, {low(ctx->r4)});
    half(rdram, 0x80098562u, static_cast<int>(low(ctx->r4)));
}
// The real scan forgets the save port in mode 2 and leaves port -1 when it
// finds nothing. Some replies do neither, to reach the code that expects it.
void func_80069710(uint8_t* rdram, recomp_context* ctx) {
    service("scan", rdram, {low(ctx->r4)});
    const int result = forced_scan_result != kUnforced ? forced_scan_result
                                                        : one_of({0, 0, 0, 0, 0, 0, -1, -1, -1, -2, -2, 7});
    const uint32_t kind = reply(5);
    const int save_port = get_half(rdram, kSavePort);
    if (forced_scan_result != kUnforced) {
        word(rdram, kPort, static_cast<uint32_t>(forced_scan_port));
    } else if (kind == 0) word(rdram, kPort, static_cast<uint32_t>(save_port));
    else if (kind == 1) word(rdram, kPort, 0xffffffffu);
    else word(rdram, kPort, result == -1 ? 0xffffffffu : reply(4));
    if (forced_scan_result == kUnforced && kind >= 3 && low(ctx->r4) == 2) half(rdram, kSavePort, -1);
    ctx->r2 = address(static_cast<uint32_t>(result));
}
void func_80069E7C(uint8_t* rdram, recomp_context* ctx) {
    service("repair", rdram, {});
    ctx->r2 = address(static_cast<uint32_t>(one_of({0, 0, 1, 2, 3, 4, 5, 9, 10, 10, 11, 12, -1})));
}
void func_8006A0D4(uint8_t* rdram, recomp_context* ctx) {
    service("find", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
    ctx->r2 = address(static_cast<uint32_t>(forced_find_result != kUnforced ? forced_find_result
                                                    : one_of({1, 1, 1, 0, 0, 0, -1, -2, -3, -4, -5, 2})));
}
void func_8006A22C(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t data = stacked(rdram, ctx, 0x10), size = stacked(rdram, ctx, 0x14);
    service("save", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), data, size, digest(rdram, data, kFile)});
    ctx->r2 = address(static_cast<uint32_t>(forced_save_result != kUnforced ? forced_save_result
                                                    : one_of({0, 0, 0, -1, -2, -3, -4, -5, -6, -7, -8, 1})));
}
void func_8006A4BC(uint8_t* rdram, recomp_context* ctx) {
    service("load", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10),
                            stacked(rdram, ctx, 0x14)});
    ctx->r2 = address(static_cast<uint32_t>(forced_load_result != kUnforced ? forced_load_result
                                                    : one_of({0, 0, 0, 0, -1, -2, -3, -4, -5, -6, -7, 1})));
}
void func_8006A684(uint8_t* rdram, recomp_context* ctx) {
    service("delete", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
    ctx->r2 = address(static_cast<uint32_t>(one_of({0, 0, -1})));
}
}

// A save file: good, or wrong in its title, checksum or inverse.
static void save_file(uint8_t* rdram, Random& random, uint32_t file) {
    for (uint32_t i = 0; i < kFile; i += 4) word(rdram, file + i, random.next());
    for (uint32_t i = 0; i < 12; i += 4) word(rdram, file + i, static_cast<uint32_t>(get_word(rdram, 0x80089b20u + i)));
    uint32_t sum = 0x4321;
    for (uint32_t i = 2; i < kFile / 2; ++i) {
        const uint32_t value = i == 6 ? 0 : i == 7 ? 0xffff : static_cast<uint32_t>(MEM_HU(0, address(file + i * 2)));
        sum = (value + (sum ^ value)) & 0xffff;
    }
    half(rdram, file + 12, static_cast<int>(sum));
    half(rdram, file + 14, static_cast<int>(sum ^ 0xffff));
    if (random.chance(60)) return;
    const uint32_t bad = random.chance(50) ? random.below(16) : random.below(kFile);
    byte(rdram, file + bad, static_cast<int>(random.next()));
}

#ifndef LAMBO_GUEST_VANILLA
extern "C" void answer_automatic_prompt(uint8_t*, recomp_context*);

// A checksummed save file without the random corruption of the parity fixture.
static void valid_save_file(uint8_t* rdram, uint32_t seed) {
    Random random{seed};
    for (uint32_t i = 0; i < kFile; i += 4) word(rdram, kLoaded + i, random.next());
    for (uint32_t i = 0; i < 12; i += 4)
        word(rdram, kLoaded + i, static_cast<uint32_t>(get_word(rdram, 0x80089b20u + i)));
    uint32_t sum = 0x4321;
    for (uint32_t i = 2; i < kFile / 2; ++i) {
        const uint32_t value = i == 6 ? 0 : i == 7 ? 0xffff
            : static_cast<uint32_t>(MEM_HU(0, address(kLoaded + i * 2)));
        sum = (value + (sum ^ value)) & 0xffff;
    }
    half(rdram, kLoaded + 12, static_cast<int>(sum));
    half(rdram, kLoaded + 14, static_cast<int>(sum ^ 0xffff));
}

static int count_service(const char* name) {
    int count = 0;
    for (const Call& call : calls)
        if (call.service == name) ++count;
    return count;
}

static void port_menu(uint8_t* rdram) {
    half(rdram, 0x80098560u, 31);
    half(rdram, 0x80098562u, 31);
    half(rdram, 0x800985f0u, 0);
    half(rdram, 0x800985f2u, 0);
    half(rdram, 0x800985f4u, 0);
    half(rdram, 0x800985f6u, 2);
    half(rdram, 0x800985f8u, 0);
    word(rdram, kPort, 0);
    word(rdram, 0x800a3a2cu, 0);
    half(rdram, 0x800a3a50u, 0);
    half(rdram, 0x800a3a52u, 0);
    half(rdram, 0x800a3a54u, 0);
    half(rdram, 0x800a3a56u, 0);
    half(rdram, 0x800a3a58u, 0);
    word(rdram, 0x80111044u, 16);
    word(rdram, 0x80111048u, 0);
    word(rdram, 0x8011104cu, 64 * 256);
    for (uint32_t port = 0; port < 4; ++port) word(rdram, 0x80110f08u + port * 4, 0);
}

static void clear_forced(void) {
    forced_scan_result = forced_scan_port = kUnforced;
    forced_find_result = forced_save_result = forced_load_result = kUnforced;
}

static void report_port_flow(const char* name, std::vector<uint8_t>& memory, int saved, int loaded,
                             int prompt, int screen) {
    uint8_t* rdram = memory.data();
    std::cerr << name << ": saved=" << saved << " loaded=" << loaded << " prompt=" << prompt
              << " screen=" << screen << " message=" << get_half(rdram, 0x800985f4u)
              << " file=" << get_half(rdram, 0x800a3a54u)
              << " settled=" << get_half(rdram, 0x800a3a56u)
              << " needed=" << get_half(rdram, 0x800a3a58u) << '\n';
}

// The prompt is only queued by the Pak code; menu setup answers it once.
static bool auto_save_skips_prompt(const std::vector<uint8_t>& base) {
    std::vector<uint8_t> memory = base;
    uint8_t* rdram = memory.data();
    port_menu(rdram);
    pak_automatic = 1;
    forced_scan_result = 0;
    forced_scan_port = 0;
    forced_find_result = 0;
    forced_save_result = 0;
    forced_load_result = kUnforced;
    run(func_8004FE54, memory, {}, kNoResult);
    const int queued_saved = count_service("save"), queued_loaded = count_service("load");
    const int queued_prompt = get_half(rdram, 0x800985f2u), queued_screen = get_half(rdram, 0x80098562u);
    const bool queued_ok = queued_saved == 0 && queued_loaded == 0 && queued_prompt == 6 && queued_screen == 30;
    const uint64_t answered = run(answer_automatic_prompt, memory, {}, kInteger);
    const int saved = count_service("save"), loaded = count_service("load");
    const int prompt = get_half(rdram, 0x800985f2u), screen = get_half(rdram, 0x80098562u);
    const bool ok = queued_ok && answered == 1 && saved == 1 && loaded == 0 && prompt == 0 &&
                    screen == 1 && get_half(rdram, 0x800985f4u) == 0 &&
                    get_half(rdram, 0x800a3a54u) == 1 && get_half(rdram, 0x800a3a56u) == 1 &&
                    get_half(rdram, 0x800a3a58u) == 0;
    if (!ok)
        report_port_flow("port save flow", memory, saved, loaded, prompt, screen);
    clear_forced();
    pak_automatic = 0;
    return ok;
}

static bool auto_load_skips_prompt(const std::vector<uint8_t>& base) {
    std::vector<uint8_t> memory = base;
    uint8_t* rdram = memory.data();
    port_menu(rdram);
    valid_save_file(rdram, 0x51f15e5u);
    for (uint32_t i = 0; i < kFile; ++i) byte(rdram, kRecords + i, 0);
    pak_automatic = 1;
    forced_scan_result = 0;
    forced_scan_port = 0;
    forced_find_result = 1;
    forced_load_result = 0;
    forced_save_result = kUnforced;
    run(func_8004FE54, memory, {}, kNoResult);
    const int queued_saved = count_service("save"), queued_loaded = count_service("load");
    const int queued_prompt = get_half(rdram, 0x800985f2u), queued_screen = get_half(rdram, 0x80098562u);
    const bool queued_ok = queued_saved == 0 && queued_loaded == 0 && queued_prompt == 5 && queued_screen == 30;
    const uint64_t answered = run(answer_automatic_prompt, memory, {}, kInteger);
    const int saved = count_service("save"), loaded = count_service("load");
    const int prompt = get_half(rdram, 0x800985f2u), screen = get_half(rdram, 0x80098562u);
    const bool copied = !std::memcmp(rdram + (kRecords - 0x80000000u), rdram + (kLoaded - 0x80000000u), kFile);
    const bool ok = queued_ok && answered == 1 && saved == 0 && loaded == 1 && prompt == 0 && screen == 1 &&
                    copied && get_half(rdram, 0x800a3a56u) == 1 && get_half(rdram, 0x800a3a58u) == 0;
    if (!ok)
        report_port_flow("port load flow", memory, saved, loaded, prompt, screen);
    clear_forced();
    pak_automatic = 0;
    return ok;
}

// A save entry point scans for a Pak that was not ready: it writes once and
// never loads, whether or not the save was marked needed.
static bool save_records_recovery(const std::vector<uint8_t>& base, int needed) {
    std::vector<uint8_t> memory = base;
    uint8_t* rdram = memory.data();
    port_menu(rdram);
    word(rdram, 0x800a3a2cu, static_cast<uint32_t>(-1));
    half(rdram, 0x800a3a54u, 1);
    half(rdram, 0x800a3a50u, 1);
    half(rdram, 0x800a3a56u, 1);
    half(rdram, 0x800a3a58u, needed);
    pak_automatic = 1;
    forced_scan_result = 0;
    forced_scan_port = 0;
    forced_find_result = 1;
    forced_save_result = 0;
    forced_load_result = 0;
    run(func_80050274, memory, {}, kNoResult);
    const int saved = count_service("save"), loaded = count_service("load");
    const int prompt = get_half(rdram, 0x800985f2u), screen = get_half(rdram, 0x80098562u);
    const bool ok = saved == 1 && loaded == 0 && prompt == 0 && screen == 1 &&
                    get_half(rdram, 0x800985f4u) == 0 && get_half(rdram, 0x800a3a58u) == 0;
    if (!ok)
        std::cerr << "port save recovery needed=" << needed << ": saved=" << saved << " loaded=" << loaded
                  << " prompt=" << prompt << " screen=" << screen << '\n';
    clear_forced();
    pak_automatic = 0;
    return ok;
}

static bool reinsert_pak_recovery(const std::vector<uint8_t>& base) {
    std::vector<uint8_t> memory = base;
    uint8_t* rdram = memory.data();
    port_menu(rdram);
    half(rdram, 0x800985f2u, 0);
    half(rdram, 0x800985f4u, 30);
    half(rdram, 0x800a3a54u, 1);
    half(rdram, 0x800a3a56u, 1);
    half(rdram, 0x800a3a58u, 1);
    pak_automatic = 1;
    forced_scan_result = 0;
    forced_scan_port = 0;
    forced_find_result = 1;
    forced_save_result = 0;
    forced_load_result = 0;
    run(func_8004F5F0, memory, {}, kNoResult);
    const int saved = count_service("save"), loaded = count_service("load");
    const int prompt = get_half(rdram, 0x800985f2u), screen = get_half(rdram, 0x80098562u);
    const bool ok = saved == 1 && loaded == 0 && prompt == 0 && screen == 1 &&
                    get_half(rdram, 0x800985f4u) == 0 && get_half(rdram, 0x800a3a58u) == 0;
    if (!ok) report_port_flow("port reinsert recovery", memory, saved, loaded, prompt, screen);
    clear_forced();
    pak_automatic = 0;
    return ok;
}

static bool changed_pak_recovery(const std::vector<uint8_t>& base, int needed) {
    std::vector<uint8_t> memory = base;
    uint8_t* rdram = memory.data();
    port_menu(rdram);
    valid_save_file(rdram, 0x51f15e5u);
    for (uint32_t i = 0; i < kFile; ++i) byte(rdram, kRecords + i, 0);
    half(rdram, 0x800985f2u, 0);
    half(rdram, 0x800985f4u, 16);
    half(rdram, 0x800a3a54u, 1);
    half(rdram, 0x800a3a56u, 1);
    half(rdram, 0x800a3a58u, needed);
    pak_automatic = 1;
    forced_scan_result = 0;
    forced_scan_port = 0;
    forced_find_result = 1;
    forced_save_result = 0;
    forced_load_result = 0;
    run(func_8004F5F0, memory, {}, kNoResult);
    const int queued_saved = count_service("save"), queued_loaded = count_service("load");
    const int queued_prompt = get_half(rdram, 0x800985f2u), queued_screen = get_half(rdram, 0x80098562u);
    const bool queued_ok = queued_saved == 0 && queued_loaded == 0 &&
                           queued_prompt == (needed ? 6 : 5) && queued_screen == 30;
    const uint64_t answered = run(answer_automatic_prompt, memory, {}, kInteger);
    const int saved = count_service("save"), loaded = count_service("load");
    const int prompt = get_half(rdram, 0x800985f2u), screen = get_half(rdram, 0x80098562u);
    const bool copied = needed ||
        !std::memcmp(rdram + (kRecords - 0x80000000u), rdram + (kLoaded - 0x80000000u), kFile);
    const bool ok = queued_ok && answered == 1 && saved == (needed ? 1 : 0) && loaded == (needed ? 0 : 1) &&
                    prompt == 0 && screen == 1 && copied &&
                    (needed || get_half(rdram, 0x800a3a56u) == 1) &&
                    get_half(rdram, 0x800a3a58u) == 0;
    if (!ok) report_port_flow(needed ? "port changed save" : "port changed load",
                              memory, saved, loaded, prompt, screen);
    clear_forced();
    pak_automatic = 0;
    return ok;
}
#endif

static std::vector<uint32_t> menu(uint8_t* rdram, Random& random, unsigned) {
    const auto set = [&](uint32_t address, std::initializer_list<int> values) { half(rdram, address, random.pick(values)); };
    word(rdram, kSeed, random.next());
    set(0x80098560u, {18, 19, 20, 29, 30, 31, 31, 1});
    half(rdram, 0x80098562u, static_cast<int>(random.next()));
    half(rdram, 0x8009858eu, random.between(0, 4));
    half(rdram, 0x800985f0u, random.chance(80) ? random.between(0, 15) : random.pick({0, 15}));
    set(0x800985f2u, {0, 0, 1, 2, 3, 4, 5, 6, 7});
    half(rdram, 0x800985f4u, random.chance(70) ? random.pick({0, 2, 4, 15, 16, 16, 24, 27, 30, 31, 33}) : random.between(-1, 36));
    set(0x800985f6u, {0, 1, 2, 2, 3});
    half(rdram, kSavePort, random.between(-1, 3));
    word(rdram, kPort, static_cast<uint32_t>(random.chance(50) ? get_half(rdram, kSavePort) : random.between(-1, 3)));
    word(rdram, 0x800a3a2cu, static_cast<uint32_t>(random.pick({0, 0, 0, 0, -1, -2})));
    for (uint32_t a = 0x800a3a50u; a < 0x800a3a5au; a += 2) half(rdram, a, random.chance(50) ? random.between(1, 3) : 0);
    for (uint32_t port = 0; port < 4; ++port) word(rdram, 0x80110f08u + port * 4, random.chance(20));
    word(rdram, 0x80112670u, random.next());
    word(rdram, 0x80098840u, random.next());
    for (uint32_t i = 0; i < 4; ++i) half(rdram, 0x800986b0u + i * 2, static_cast<int>(random.next()));
    word(rdram, 0x80111044u, random.chance(80) ? 16 : random.below(17));
    word(rdram, 0x80111048u, random.below(17));
    word(rdram, 0x8011104cu, random.chance(50) ? random.below(124) * 256 : random.between(6 * 256, 8 * 256));
    for (uint32_t a = 0x80111850u; a < 0x80111bd0u; a += 4) word(rdram, a, random.next());
    save_file(rdram, random, kLoaded);
    save_file(rdram, random, kRecords);
    return {random.chance(50) ? kLoaded : kRecords};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
#ifndef LAMBO_GUEST_VANILLA
    if (!auto_save_skips_prompt(base) || !auto_load_skips_prompt(base) ||
        !save_records_recovery(base, 1) || !save_records_recovery(base, 0) ||
        !reinsert_pak_recovery(base) || !changed_pak_recovery(base, 0) ||
        !changed_pak_recovery(base, 1))
        return 1;
#endif
    int failed = 0;
    // docs/save-code-source.md explains the outcomes that cannot happen.
#define COMPARE(name, cases, ...) failed |= COMPARE_BODY(func_##name, base, cases, menu, __VA_ARGS__);
    COMPARE(8004EC98, 1000, {})
    COMPARE(8004ED64, 1500, {})
    COMPARE(8004EE54, 200, {})
    COMPARE(8004EE90, 500, {})
    COMPARE(8004EEC8, 500, {})
    COMPARE(8004EF0C, 6000, {})
    COMPARE(8004F5F0, 8000, {0x8004ed9du})
    COMPARE(8004FBDC, 4000, {})
    COMPARE(8004FE54, 6000, std::set<uint32_t>{0x8004f3b5u, 0x8004f53du})
    COMPARE(80050274, 6000, std::set<uint32_t>{0x8004f809u, 0x8004fa84u})
    COMPARE(800506C8, 1000, {}, 1, kInteger)
    COMPARE(80050778, 2000, {}, 1, kInteger)
    return failed;
}
