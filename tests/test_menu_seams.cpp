// Host side of the guest task submit and player name calls: order, and the
// arguments taken from guest registers.
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "recomp.h"
#include "lambo_guest_calls.h"

namespace {
std::vector<std::string> ran;
uint8_t* seen = nullptr;
uint32_t received = 0;

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}
void note(const char* name, uint8_t* rdram, uint32_t argument) {
    ran.push_back(name);
    seen = rdram;
    received = argument;
}
} // namespace

extern "C" {
void lambo_graphics_task_prepare(uint8_t* rdram, uint32_t task) { note("prepare", rdram, task); }
void lambo_rt_probe_task_publish(uint8_t* rdram) { note("publish", rdram, received); }
void lambo_player_name_seed(uint8_t* rdram) { note("seed", rdram, 0); }
void lambo_player_name_save(uint8_t* rdram) { note("save", rdram, 0); }
void lambo_player_name_restore_for_record(uint8_t* rdram, int player) {
    note("restore", rdram, static_cast<uint32_t>(player));
}
}

int main() {
    uint8_t memory[16]{};
    recomp_context ctx{};
    ctx.r4 = static_cast<gpr>(static_cast<int32_t>(0x800bf1e8u));
    lambo_task_publish(memory, &ctx);
    require(ran == std::vector<std::string>{"prepare", "publish"}, "the list is prepared before it is published");
    require(seen == memory && received == 0x800bf1e8u, "the task address must arrive unchanged");
    ran.clear();
    lambo_name_seed(memory, &ctx);
    lambo_name_save(memory, &ctx);
    ctx.r4 = static_cast<gpr>(-1);
    lambo_name_restore(memory, &ctx);
    require(ran == std::vector<std::string>{"seed", "save", "restore"}, "each name call runs its own host function");
    require(received == 0xffffffffu, "the player index is signed");
    std::cout << "menu seam tests passed\n";
}
