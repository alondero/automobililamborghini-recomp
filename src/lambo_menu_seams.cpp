// Host side of the guest calls made by guest/task_submit.c, guest/lap_times.c,
// guest/best_races.c and guest/menu_setup.c. All of them run synchronously on the game thread.
// Order and failure behavior: docs/race-helpers-source.md.
#include "lambo_guest_calls.h"
#include "lambo_player_name.h"

extern "C" {
void lambo_graphics_task_prepare(uint8_t* rdram, uint32_t task_address);
void lambo_rt_probe_task_publish(uint8_t* rdram);
}

// RSP task address in a0, its display list complete and not yet sent. The
// native record copy must see the prepared list, so the order is fixed.
extern "C" void lambo_task_publish(uint8_t* rdram, recomp_context* ctx) {
    lambo_graphics_task_prepare(rdram, static_cast<uint32_t>(ctx->r4));
    lambo_rt_probe_task_publish(rdram);
}

// Puts the saved name in the name editor before the guest measures it.
extern "C" void lambo_name_seed(uint8_t* rdram, recomp_context*) { lambo_player_name_seed(rdram); }

extern "C" void lambo_name_save(uint8_t* rdram, recomp_context*) { lambo_player_name_save(rdram); }

// Zero-based player in a0.
extern "C" void lambo_name_restore(uint8_t* rdram, recomp_context* ctx) {
    lambo_player_name_restore_for_record(rdram, static_cast<int32_t>(ctx->r4));
}
