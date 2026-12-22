// Host functions behind src/lambo_menu_seams.cpp, recorded in call order. The
// compiled guest reaches them through the production adapters. The oracle
// reaches them through the hooks it had before it became guest source.
#pragma once
#include "race_core_parity.h"

extern "C" {
void lambo_graphics_task_prepare(uint8_t* rdram, uint32_t task) {
    // The whole scheduler message, which starts 0x10 bytes before the task.
    std::vector<uint32_t> message = {task};
    for (uint32_t i = 0; i < 0x58; i += 4)
        message.push_back(static_cast<uint32_t>(parity::get_word(rdram, task - 0x10 + i)));
    parity::record("prepare task", rdram, std::move(message));
}
void lambo_rt_probe_task_publish(uint8_t* rdram) { parity::record("publish task", rdram, {}); }
void lambo_player_name_seed(uint8_t* rdram) {
    parity::record("seed name", rdram, {});
    // Visible in the name length only when the name is seeded before it is measured.
    parity::word(rdram, 0x800a4828u, 0x53454544u);
}
void lambo_player_name_save(uint8_t* rdram) { parity::record("save name", rdram, {}); }
void lambo_player_name_restore_for_record(uint8_t* rdram, int player) {
    parity::record("restore name", rdram, {static_cast<uint32_t>(player)});
    // Visible in the record only when the name is restored before it is copied.
    if (player == 0) parity::word(rdram, 0x800a4828u, 0x53415645u + static_cast<uint32_t>(parity::calls.size()));
}
}
