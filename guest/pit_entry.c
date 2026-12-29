#include "pit_state.h"
#include "race_world.h"

/* Recovered USA pit entry, start_pit_stop, runtime 0x80069F20..0x80069FC0: a
 * player's car has reached the pit lane, so the pit crew takes over.
 * Evidence: docs/track-geometry-source.md. */

#define pump_voice pit_voice                    /* the sound that unused_pull_away_pitch changes */

void start_pit_display(s32 player);     /* resets the pit display */

__attribute__((noinline, section(".recomp_patch")))
void start_pit_stop(s32 player_argument) {
    const s16 player = (s16)player_argument;
    RaceTime *const clock = &pit_clocks[player];
    pit_restart[player] = 1;
    start_pit_display(player);
    clock->part[TICKS] = 0;
    clock->part[SECONDS] = 0;
    clock->part[MINUTES] = 0;
    pump_voice = 62;
    pit_engine_ticks = 0;
}
