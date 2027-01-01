// USA main game thread parity against its generated ROM oracle. Each case boots
// once and takes some turns of the message loop, which itself never ends.
#include "race_core_parity.h"
#include "../guest/flow_seam.h"
using namespace parity;

PARITY_BODY(BootLoadInitialAssets);

constexpr uint32_t kMessages = 0x80098788u, kPads = 0x80098240u, kPadRecords = 0x800a39e0u;
constexpr int kTurns = 24;

// Everything the services choose comes from this generator, restarted by the
// first call of a boot, so both bodies meet the same machine.
static uint32_t boot_seed = 0;
static Random machine{1};
static int turn = 0;
static bool countdown_frozen = false, clock_frozen = false;
static void* leave[5];

static int16_t halfword(uint8_t* rdram, uint32_t at) { return MEM_H(0, address(at)); }

static void read_pads(uint8_t* rdram) {
    for (uint32_t port = 0; port < 4; ++port) {
        half(rdram, kPadRecords + port * 6, static_cast<int>(machine.next() & 0xffff));
        byte(rdram, kPadRecords + port * 6 + 2, machine.chance(40) ? machine.pick({-51, -50, 50, 51}) : machine.between(-128, 127));
        byte(rdram, kPadRecords + port * 6 + 3, machine.chance(40) ? machine.pick({-51, -50, 50, 51}) : machine.between(-128, 127));
    }
}

// What the rest of the game may leave behind between two turns.
static void play(uint8_t* rdram) {
    half(rdram, 0x800ce6b0, machine.between(1, 5));
    half(rdram, 0x800ce6b4, machine.between(0, 2));
    half(rdram, 0x800ce808, machine.chance(10));
    if (machine.chance(30)) half(rdram, 0x800ce6b0, 3), half(rdram, 0x800ce6b4, 1);
    if (machine.chance(40)) half(rdram, 0x800ce76e, machine.pick({0, 1, 2, 7, 8, 9, 40, -3}));
    if (machine.chance(60)) half(rdram, 0x800ce772, machine.between(50, 60));
    if (machine.chance(30)) half(rdram, 0x80098270, machine.between(-1, 3));
    if (machine.chance(30)) half(rdram, 0x80098272, machine.between(0, 1));
    if (machine.chance(30)) half(rdram, 0x8008c184, machine.between(0, 1));
    if (machine.chance(30)) half(rdram, 0x8008c188, machine.between(0, 3));
    if (machine.chance(20)) byte(rdram, 0x800a39d8, machine.between(0, 15));
    if (machine.chance(20)) half(rdram, 0x800a3a28, machine.between(0, 1));
    for (uint32_t port = 0; port < 4; ++port) {
        half(rdram, 0x809020d4u + port * 0x84, machine.between(-1, 4));
        half(rdram, 0x800a3a08u + port * 2, machine.between(0, 1));
        half(rdram, 0x800a39f8u + port * 2, static_cast<int>(machine.next() & 0xffff));
        for (const uint32_t clock : {0x80098768u + port * 8, 0x80098850u + port * 8}) {
            half(rdram, clock + 6, machine.between(54, 60));
            half(rdram, clock + 4, machine.chance(60) ? 59 : machine.between(0, 59));
            half(rdram, clock + 2, machine.chance(60) ? 59 : machine.between(0, 59));
            half(rdram, clock, machine.chance(40) ? 99 : machine.between(0, 98));
        }
    }
}

static void registers(const char* name, uint8_t* rdram, recomp_context* ctx, int count, int stack_words = 0) {
    const uint32_t all[] = {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)};
    std::vector<uint32_t> arguments(all, all + count);
    for (int i = 0; i < stack_words; ++i) arguments.push_back(stacked(rdram, ctx, 0x10 + i * 4));
    record(name, rdram, std::move(arguments));
}

static void end_turn(uint8_t* rdram) {
    record("idle", rdram, {});
    if (++turn == kTurns) __builtin_longjmp(leave, 1);
    countdown_frozen = machine.chance(20);
    clock_frozen = machine.chance(20);
    play(rdram);
}
static void start_machine() {
    machine = Random{boot_seed};
    turn = 0;
    countdown_frozen = clock_frozen = false;
}

extern "C" {
#define SERVICE(name, count, stack_words) \
    void name(uint8_t* rdram, recomp_context* ctx) { registers(#name, rdram, ctx, count, stack_words); }
SERVICE(func_80074B90, 4, 1)
SERVICE(func_80074B40, 3, 0)
SERVICE(func_80066C10, 4, 0)
SERVICE(func_80074D30, 1, 0)
SERVICE(func_80074F90, 4, 2)
SERVICE(func_80008E08, 3, 0)
SERVICE(func_80066D48, 2, 0)
SERVICE(func_8003F304, 0, 0)
SERVICE(func_8000A520, 0, 0)
SERVICE(func_800751E4, 4, 0)
SERVICE(func_80075278, 4, 0)
SERVICE(func_80075500, 4, 3)
SERVICE(func_800756B4, 4, 4)
SERVICE(func_80006018, 0, 0)
SERVICE(func_8006A910, 0, 0)
SERVICE(func_80073DD0, 1, 0)
SERVICE(func_8006A8B4, 2, 0)
#undef SERVICE
void func_80066F84(uint8_t* rdram, recomp_context* ctx) { sound(rdram, ctx); }
// The ticks of guest/native_ticks.c are off, as in the original; test_native_tick_rate.cpp turns them on.
void lambo_physics_option(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }
void lambo_half_retrace(uint8_t*, recomp_context*) { std::cerr << "a tick in the original game\n"; std::exit(1); }
void continue_update(uint8_t*, recomp_context*) { std::cerr << "a tick in the original game\n"; std::exit(1); }

#define RUNTIME(name, count, stack_words) \
    static void run_##name(uint8_t* rdram, recomp_context* ctx) { registers(#name, rdram, ctx, count, stack_words); } \
    void name(uint8_t* rdram, recomp_context* ctx) { run_##name(rdram, ctx); } \
    void name##_recomp(uint8_t* rdram, recomp_context* ctx) { run_##name(rdram, ctx); }
RUNTIME(osCreateMesgQueue, 3, 0)
RUNTIME(osCreateThread, 4, 2)
RUNTIME(osStartThread, 1, 0)
RUNTIME(osSetEventMesg, 3, 0)
#undef RUNTIME

void func_80074AB0(uint8_t* rdram, recomp_context* ctx) {
    registers("scheduler queue", rdram, ctx, 1);
    ctx->r2 = address(0x80098f80u);
}
void func_80069710(uint8_t* rdram, recomp_context* ctx) {
    registers("find controllers", rdram, ctx, 1);
    byte(rdram, 0x800a39d8, machine.between(0, 15));
    word(rdram, 0x80110f48, machine.next());
    for (uint32_t port = 0; port < 4; ++port) word(rdram, 0x80110f08u + port * 4, machine.chance(20));
    ctx->r2 = address(static_cast<uint32_t>(machine.pick({0, 0, 0, 0, -1, -2, 1})));
}
void func_8006A0D4(uint8_t* rdram, recomp_context* ctx) {
    registers("find save file", rdram, ctx, 4, 1);
    word(rdram, 0x8011104c, machine.between(0x400, 0x900));
    word(rdram, 0x80111044, machine.between(0, 3));
    word(rdram, 0x80111048, machine.between(0, 3));
    ctx->r2 = address(static_cast<uint32_t>(machine.pick({1, 1, 1, 0, 0, -1, -2, -3, 2, -4})));
}
void func_80074DF4(uint8_t* rdram, recomp_context* ctx) {
    registers("take controller read", rdram, ctx, 1);
    read_pads(rdram);
}
static void receive(uint8_t* rdram, recomp_context* ctx) {
#ifdef LAMBO_GUEST_VANILLA
    // The loop has no wait of the port to leave from: a turn ends at its message.
    if (low(ctx->r4) == kMessages) end_turn(rdram);
#endif
    // A message pointer is written through an address on the caller's stack.
    const bool stores = low(ctx->r5) != 0;
    record("osRecvMesg", rdram, {low(ctx->r4), stores, low(ctx->r6)});
    ctx->r2 = address(0xffffffffu);
    if (low(ctx->r4) == kPads) {
        if (low(ctx->r6) || machine.chance(60)) ctx->r2 = 0;
    } else if (machine.chance(85)) {
        const int type = machine.pick({1, 1, 1, 2, 2, 2, 2, 4, 3});
        half(rdram, 0x80300000u + static_cast<uint32_t>(type) * 16, type);
        word(rdram, low(ctx->r5), 0x80300000u + static_cast<uint32_t>(type) * 16);
        ctx->r2 = 0;
    }
}
void osRecvMesg(uint8_t* rdram, recomp_context* ctx) { receive(rdram, ctx); }
void osRecvMesg_recomp(uint8_t* rdram, recomp_context* ctx) { receive(rdram, ctx); }

// The game update can load a save state from another build of the port, which
// replaces the whole stack. The loop must not depend on what was there.
void func_800028D0(uint8_t* rdram, recomp_context* ctx) {
    record("game update", rdram, {});
    if (machine.chance(30))
        for (uint32_t at = low(ctx->r29) - 0x100; at < kGuestStack + 0x20; at += 4) word(rdram, at, 0xdeadbeefu);
}

void lambo_mod_boot(uint8_t* rdram, recomp_context*) {
    record("mod boot", rdram, {});
    start_machine();
}
void lambo_test_task_begin(uint8_t* rdram) { record("task begin", rdram, {}); }
void lambo_flow_seam(uint8_t* rdram, recomp_context* ctx) {
    if (static_cast<int>(ctx->r4) != FLOW_SEAM_TASK_BEGIN) std::abort();
    lambo_test_task_begin(rdram);
}
void lambo_test_pads_read(uint8_t* rdram) { record("pads read", rdram, {}); }
void lambo_pads_read(uint8_t* rdram, recomp_context*) { lambo_test_pads_read(rdram); }

// The cheats were hooks that put the old value back in the stored register.
void lambo_cheat_countdown(uint8_t*, recomp_context* ctx) { if (countdown_frozen) ctx->r11 = ctx->r24; }
void lambo_cheat_lap_timer(uint8_t*, recomp_context* ctx) { if (clock_frozen) ctx->r11 = ctx->r24; }
void lambo_cheat_current_lap_timer(uint8_t*, recomp_context* ctx) { if (clock_frozen) ctx->r13 = ctx->r15; }
void lambo_is_countdown_frozen(uint8_t*, recomp_context* ctx) { ctx->r2 = countdown_frozen; }
void lambo_is_race_clock_frozen(uint8_t*, recomp_context* ctx) { ctx->r2 = clock_frozen; }

void lambo_main_loop_idle(uint8_t* rdram) { end_turn(rdram); }
void lambo_main_loop_wait(uint8_t* rdram, recomp_context*) { lambo_main_loop_idle(rdram); }
}

template <Body body> __attribute__((noinline)) static void boot(uint8_t* rdram, recomp_context* ctx) {
#ifdef LAMBO_GUEST_VANILLA
    start_machine();    // no mod boot call does it
#endif
    if (__builtin_setjmp(leave) == 0) body(rdram, ctx);
}

static std::vector<uint32_t> machine_state(uint8_t* rdram, Random& random, unsigned) {
    boot_seed = random.next() | 1;
    // No store of a default may hide behind memory that is already zero.
    static constexpr struct { uint32_t start, end; } written[] = {
        {0x80098200u, 0x80098900u}, {0x80099180u, 0x800991a0u}, {0x800a2be0u, 0x800a2c00u}, {0x800a3900u, 0x800a3a80u},
        {0x800a4160u, 0x800a4870u}, {0x800c6bf0u, 0x800c6c30u}, {0x800ce600u, 0x800ce830u}, {0x80120ba0u, 0x801212b0u}};
    for (const auto& range : written)
        for (uint32_t at = range.start; at < range.end; at += 4) word(rdram, at, random.next());
    word(rdram, 0x80000300, static_cast<uint32_t>(random.between(0, 2)));
    word(rdram, 0x800a39c8, 0x80100000u + random.below(16) * 0x1000);
    word(rdram, 0x80112670, random.next());
    word(rdram, 0x800a2d00, random.next());
    return {};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return parity::compare("BootLoadInitialAssets", boot<BootLoadInitialAssets>, boot<BootLoadInitialAssets_reference>,
                           base, 4000, machine_state, {});
}
