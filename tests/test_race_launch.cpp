// guest/game_states.c starts the race that the developer warp asks for. Checks
// what it stores, when it stops the sound and enters the race state, and that the
// update waits for queued menu frames. No cartridge is needed.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "recomp.h"
#include "../guest/launch_request.h"

extern "C" void func_800028D0(uint8_t*, recomp_context*);

namespace {
constexpr uint32_t kState = 0x800ce6acu, kTasks = 0x80098270u;
std::array<int, LAUNCH_OPTION_COUNT> request;
std::vector<std::string> calls;
int order = FRAME_LAUNCH;
bool replace_stack = false;
bool skip_copyright = false;

gpr at(uint32_t address) { return static_cast<int32_t>(address); }
void require(bool condition, const std::string& message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}
void note(const char* name, uint8_t* rdram) {
    calls.push_back(std::string(name) + " " + std::to_string(MEM_H(0, at(kState))));
}
}

extern "C" {
#define SERVICE(name) void name(uint8_t* rdram, recomp_context*) { note(#name, rdram); }
SERVICE(func_80008ECC) SERVICE(func_80009008) SERVICE(func_80038520) SERVICE(func_80038598)
SERVICE(func_80038794) SERVICE(func_80038818) SERVICE(func_80038BD8) SERVICE(func_80038C88)
SERVICE(func_80038CD4) SERVICE(func_80038D20) SERVICE(func_80038D6C) SERVICE(func_8004DCC0)
SERVICE(boot_pad_apply_calibration) SERVICE(func_800030F8) SERVICE(func_800674C0) SERVICE(func_80067658)
SERVICE(func_800676B4) SERVICE(func_80067720) SERVICE(func_80006018) SERVICE(func_80079680)
SERVICE(lambo_car_card) SERVICE(lambo_frame_end)
void lambo_frame_run(uint8_t* rdram, recomp_context* ctx) {
    note("lambo_frame_run", rdram);
    // A loaded save state replaces the whole stack, this body's frame included.
    if (replace_stack)
        for (gpr word = ctx->r29 - 0x200; word < at(0x807ff020u); word += 4)
            MEM_W(0, word) = static_cast<int32_t>(0xdeadbeefu);
}
void lambo_quick_restart(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }
void lambo_flow_seam(uint8_t*, recomp_context*) { std::abort(); }     // never without a restart
void lambo_music_refresh(uint8_t*, recomp_context* ctx) { ctx->r2 = static_cast<gpr>(-1); }
void lambo_frame_begin(uint8_t*, recomp_context* ctx) { ctx->r2 = order; }
void lambo_skip_copyright_screen(uint8_t*, recomp_context* ctx) { ctx->r2 = skip_copyright ? 1 : 0; }
void lambo_launch_option(uint8_t*, recomp_context* ctx) {
    ctx->r2 = static_cast<gpr>(request.at(static_cast<size_t>(ctx->r4)));
}
void switch_error(const char*, uint32_t, uint32_t) { std::abort(); }
recomp_func_t* get_function(int32_t) { std::abort(); }
}

int main() {
    // The guest's constants and jump tables are not needed on this path.
    const auto run = [&](std::vector<uint8_t>& memory, int tasks) {
        uint8_t* rdram = memory.data();
        MEM_H(0, at(kTasks)) = static_cast<int16_t>(tasks);
        recomp_context ctx{};
        ctx.f_odd = &ctx.f0.u32h;
        ctx.r29 = at(0x807ff000u);
        calls.clear();
        func_800028D0(rdram, &ctx);
    };
    const auto check = [&](const std::vector<uint8_t>& before, std::vector<uint8_t>& after,
                           const std::vector<std::pair<uint32_t, int>>& stores) {
        std::vector<uint8_t> expected = before;
        uint8_t* rdram = expected.data();
        MEM_H(0, at(kTasks)) = 1;
        for (const auto& [address, value] : stores) MEM_H(0, at(address)) = static_cast<int16_t>(value);
        // Below the entry stack pointer is this call's own frame.
        for (size_t i = 0; i < expected.size(); ++i)
            require(expected[i] == after[i] || (i >= 0x7fe000 && i < 0x7ff020),
                    "unexpected guest store near " + std::to_string(0x80000000u + i));
    };

    // The port's own memory starts as zeros; guest/native_ticks.h reads a word of it.
    std::vector<uint8_t> menu(0x902000);
    std::fill(menu.begin(), menu.begin() + 0x800000, uint8_t(0x11));
    {
        uint8_t* rdram = menu.data();
        MEM_H(0, at(kState)) = 6;
        MEM_W(0, at(0x800a39cc)) = static_cast<int32_t>(0x80400000u);      // display list
        MEM_H(0, at(0x800a2d04)) = 0;                                     // no fade
    }
    // With a menu frame queued, the update stops right after the launch.
    request = {3, 2, 30, 7, 0, 1, 1, 1};
    std::vector<uint8_t> memory = menu;
    run(memory, 1);
    require(calls == std::vector<std::string>{"func_800676B4 6", "func_80008ECC 6"},
            "the sound stops before the race state begins, and nothing else runs");
    std::vector<std::pair<uint32_t, int>> stores = {
        {0x800ce7a4, 1}, {0x800ce7a8, 1}, {0x800ce6a4, 3}, {0x800ce6a6, 1}, {0x800ce6b4, 0}, {0x800ce6ba, 0},
        {0x800ce6c0, 2}, {0x800ce6e0, 30}, {0x800ce7e8, 7}, {0x800ce7ea, 7}, {0x800ce7ec, 7}, {0x800ce7f8, 1}, {kState, 7}};
    for (uint32_t round = 0; round < 8; ++round) stores.push_back({0x800ce700u + round * 2, 1});
    check(menu, memory, stores);

    // Difficulty, direction and gearbox keep the player's choice unless the request sets them.
    request = {1, 5, 3, 0, 2, LAUNCH_KEEP, LAUNCH_KEEP, LAUNCH_KEEP};
    memory = menu;
    run(memory, 1);
    check(menu, memory, {{0x800ce6a4, 1}, {0x800ce6a6, 1}, {0x800ce6b4, 2}, {0x800ce6ba, 0},
                         {0x800ce6c0, 5}, {0x800ce6e0, 3}, {0x800ce7e8, 0}, {kState, 7}});

    // The next update still waits, and the one after the last frame loads the race.
    order = FRAME_RUN;
    run(memory, 1);
    require(calls.empty(), "a race waits for queued menu frames");
    run(memory, 0);
    require(calls.size() > 2 && calls[0] == "lambo_frame_run 7" && calls[1] == "func_80009008 7" &&
            calls[2] == "boot_pad_apply_calibration 7", "race setup runs in the same update");
    // Only the race state waits.
    memory = menu;
    run(memory, 2);
    require(!calls.empty() && calls[0] == "lambo_frame_run 6", "a menu does not wait for its own frames");
    // The copyright screen is state 3. With the skip setting off it runs as
    // usual; with it on, the title screen opens in the same update.
    const auto has_call = [&](const std::string& call) {
        return std::find(calls.begin(), calls.end(), call) != calls.end();
    };
    skip_copyright = false;
    memory = menu;
    {
        uint8_t* rdram = memory.data();
        MEM_H(0, at(kState)) = 3;
        MEM_H(0, at(0x800ce794u)) = 2;
        run(memory, 0);
        require(has_call("func_80038794 3") && has_call("func_80038818 4") &&
                !has_call("func_80038BD8 5"),
                "the copyright screen ran when the skip was off");
        require(MEM_H(0, at(kState)) == 4 && MEM_H(0, at(0x800ce794u)) == 0,
                "the copyright screen did not advance to its running state");
    }
    skip_copyright = true;
    memory = menu;
    {
        uint8_t* rdram = memory.data();
        MEM_H(0, at(kState)) = 3;
        MEM_H(0, at(0x800ce794u)) = 2;
        run(memory, 0);
        require(has_call("func_80038BD8 5") && has_call("func_80038D6C 6"),
                "the skip did not open the title screen");
        require(!has_call("func_80038794 3") && !has_call("func_80038818 4"),
                "the skip still ran the copyright screen");
        require(MEM_H(0, at(kState)) == 6 && MEM_H(0, at(0x800ce794u)) == 0,
                "the skip did not reset the circuit or enter the running menu");
    }
    skip_copyright = false;
    // No value may cross lambo_frame_run() on the stack.
    for (int state = 0; state < 19; ++state) {
        std::vector<uint8_t> first = menu;
        { uint8_t* rdram = first.data(); MEM_H(0, at(kState)) = static_cast<int16_t>(state); }
        std::vector<uint8_t> second = first;
        replace_stack = false;
        run(first, 0);
        const std::vector<std::string> expected = calls;
        replace_stack = true;
        run(second, 0);
        first.resize(0x7fe000);
        second.resize(0x7fe000);
        require(calls == expected && first == second, "a replaced stack changes state " + std::to_string(state));
    }
    order = FRAME_SKIP;
    run(memory, 0);
    require(calls.empty(), "a skipped update does nothing");
    std::cout << "PASS guest race launch\n";
}
