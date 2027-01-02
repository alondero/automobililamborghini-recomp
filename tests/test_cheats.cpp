#include "lambo_cheats.h"
#include "lambo_config.h"
#include "lambo_race_field.h"
#include "recomp.h"
#include <cstdlib>
#include <iostream>
#include <vector>

extern "C" void lambo_is_countdown_frozen(uint8_t*, recomp_context*);
extern "C" void lambo_is_race_clock_frozen(uint8_t*, recomp_context*);
extern "C" void func_8003CD84(uint8_t*, recomp_context*);
// Services of the menu setup that its reverse items do not need.
extern "C" void func_80011710(uint8_t*, recomp_context*) {}
extern "C" void func_80013328(uint8_t*, recomp_context*) {}
extern "C" void func_80054BCC(uint8_t*, recomp_context*) {}
extern "C" void lambo_name_seed(uint8_t*, recomp_context*) {}
extern "C" void answer_automatic_prompt(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }
extern "C" void func_8003F40C(uint8_t*, recomp_context*);
extern "C" void func_8003F56C(uint8_t*, recomp_context*);

// The player's choice to open the reverse circuits. Not a cheat, but the same kind of gate.
static bool reverse_open = false;
namespace lambo::config { int choice(Choice which) { return which == Choice::ReverseCircuits && reverse_open; } }

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}

int main() {
    using namespace lambo::cheats;
    std::vector<uint8_t> memory(0x900000 + LAMBO_FIELD_SIZE);
    uint8_t* rdram = memory.data();
    const gpr base = static_cast<int32_t>(0x80000000u);
    recomp_context ctx{};
    ctx.r29 = base + 0x700000;
    for (const auto& entry : catalog) require(!enabled(entry.cheat), "cheat defaults on");
    // guest/boot_loader.c asks these two questions before it steps a clock.
    // tests/test_boot_loader_parity.cpp proves what each answer does to the clocks.
    const auto countdown_frozen = [&] { ctx.r2 = 99; lambo_is_countdown_frozen(rdram, &ctx); return ctx.r2; };
    const auto clock_frozen = [&] { ctx.r2 = 99; lambo_is_race_clock_frozen(rdram, &ctx); return ctx.r2; };
    const auto untouched = memory;
    require(countdown_frozen() == 0 && clock_frozen() == 0, "clocks frozen by default");
    set_enabled(Cheat::InfiniteTime, true);
    require(countdown_frozen() == 1 && clock_frozen() == 0, "infinite time must freeze the countdown only");
    set_enabled(Cheat::InfiniteTime, false);
    set_enabled(Cheat::FreezeLapTimers, true);
    require(countdown_frozen() == 0 && clock_frozen() == 1, "freeze lap timers must leave the countdown running");
    set_enabled(Cheat::FreezeLapTimers, false);
    require(countdown_frozen() == 0 && clock_frozen() == 0, "clocks did not resume");
    require(memory == untouched, "a clock question changed RAM");

    // Real selector functions, synthetic descriptor table with the measured
    // category layout. Selection must skip locked cars normally in both
    // directions, include all variants with the cheat, and preserve unlocks.
    // 0x13D490 holds 24 descriptors, stride 24 bytes, category halfword first
    // (see docs/CAR_DIFFERENCES.md). Cursor halfwords are at 0xCE7E8 + index*2;
    // this handler's selected-player index is the one-based halfword at CE6A6.
    // Availability is 8 halfwords from 0x985C0. 0xA4170 holds progress bits;
    // a sentinel proves the cheat does not award or erase saved unlock progress.
    constexpr int categories[] = {0, 4, 1, 2, 3, 5, 6, 7};
    for (int model = 0; model < 24; ++model)
        MEM_H(0x13D490 + model * 24, base) = categories[model / 3];
    MEM_H(0x985C0, base) = 1;
    MEM_H(0x985C8, base) = 1;
    MEM_H(0xA4170, base) = 0x1234; // Sentinel saved progress.
    reverse_open = true; // Must not unlock the car sharing progress bit 0x2.
    for (int player = 1; player <= 4; ++player) {
        MEM_H(0xCE6A6, base) = player;
        const int cursor = 0xCE7E8 + (player - 1) * 2;
        MEM_H(cursor, base) = 5;
        func_8003F56C(rdram, &ctx);
        require(MEM_H(cursor, base) == 0, "stock right selector did not skip locked models");
        func_8003F40C(rdram, &ctx);
        require(MEM_H(cursor, base) == 5, "stock left selector did not skip locked models");
        set_enabled(Cheat::ExtraVehicles, true);
        for (int step = 1; step <= 24; ++step) {
            func_8003F56C(rdram, &ctx);
            require(MEM_H(cursor, base) == (5 + step) % 24, "cheat skipped a model going right");
        }
        for (int step = 1; step <= 24; ++step) {
            func_8003F40C(rdram, &ctx);
            require(MEM_H(cursor, base) == (29 - step) % 24, "cheat skipped a model going left");
        }
        set_enabled(Cheat::ExtraVehicles, false);
        func_8003F56C(rdram, &ctx);
        require(MEM_H(cursor, base) == 0, "disabling cheat did not restore selection gate");
    }
    for (int category = 0; category < 8; ++category)
        require(MEM_H(0x985C0 + category * 2, base) == (category == 0 || category == 4),
                "availability table was modified");
    require(MEM_H(0xA4170, base) == 0x1234, "saved progress was modified");
    reverse_open = false;

    // Four setup paths in func_8003CD84 gate a menu item's signed halfword
    // at descriptor+0x02: zero enables it, -1 disables it. Saved progress bit
    // 0x2 controls them normally. The setting must only change those decisions.
    struct ReverseMenu {
        int screen;
        int gate;
    };
    const ReverseMenu menus[] = {
        {3, 0x1EA702},
        {9, 0x1EA642},
        {12, 0x1EA842},
        {10, 0x1EB062},
    };
    for (const auto& menu : menus) {
        for (int players = 1; players <= 4; ++players) {
            for (int progress : {0, 1, 2, 3, 0xFFFD, 0xFFFF}) {
                for (bool unlock : {false, true, false}) {
                    MEM_H(0xA4170, base) = progress;
                    MEM_H(0xCE6A4, base) = players;
                    MEM_H(0xCE6C0, base) = 5;
                    MEM_H(0xCE7B0, base) = 1; // Live pit-stop setting sentinel.
                    MEM_H(menu.gate, base) = 123;
                    MEM_H(0x98562, base) = menu.screen;
                    const auto before = memory;
                    reverse_open = unlock;
                    func_8003CD84(rdram, &ctx);
                    require(MEM_H(menu.gate, base) == (unlock || (progress & 2) ? 0 : -1),
                            "reverse menu gate ignored the setting or an earned unlock");
                    require(MEM_HU(0xA4170, base) == progress, "the open reverse circuits modified saved progress");
                    require(MEM_H(0xCE7B0, base) == 1, "the open reverse circuits modified an active race");
                    if (menu.screen == 12)
                        require(MEM_H(0xCE6C0, base) == (players >= 3 ? 0 : 5),
                                "the open reverse circuits changed multiplayer circuit limits");
                    // Opening them must produce precisely the RAM writes
                    // of the earned-unlock path, without changing progression.
                    if (unlock) {
                        const auto cheated = memory;
                        memory = before;
                        MEM_H(0xA4170, base) = progress | 2;
                        reverse_open = false;
                        func_8003CD84(rdram, &ctx);
                        MEM_H(0xA4170, base) = progress;
                        require(memory == cheated, "the open reverse circuits changed unrelated menu state");
                    }
                }
            }
        }
    }
    std::cout << "PASS native cheats with guest clocks, selectors and reverse menus\n";
}
