#include "lambo_cheats.h"
#include "lambo_config.h"
#include "recomp.h"

// Game-thread queries of the guest source; no saved guest data or executable bytes
// are patched. See docs/cheats.md for addresses, widths and source evidence.
// guest/boot_loader.c owns both clocks and asks before each step. A frozen clock
// still runs its rollover, warning and zero checks.
extern "C" void lambo_is_countdown_frozen(uint8_t*, recomp_context* ctx) {
    ctx->r2 = lambo::cheats::enabled(lambo::cheats::Cheat::InfiniteTime);
}

extern "C" void lambo_is_race_clock_frozen(uint8_t*, recomp_context* ctx) {
    ctx->r2 = lambo::cheats::enabled(lambo::cheats::Cheat::FreezeLapTimers);
}

extern "C" void lambo_get_extra_vehicles(uint8_t*, recomp_context* ctx) {
    // Guest source owns selection state; this adapter only samples the flag.
    ctx->r2 = lambo::cheats::enabled(lambo::cheats::Cheat::ExtraVehicles);
}

extern "C" void lambo_get_reverse_tracks(uint8_t*, recomp_context* ctx) {
    // Only guest/menu_setup.c asks, for the reverse items of four setup screens.
    // Never feed the answer into a progress writer or car unlock.
    ctx->r2 = lambo::config::choice(lambo::config::Choice::ReverseCircuits) == 1;
}
