#include "race_world.h"

/* Recovered USA pit entry, start_pit_stop, runtime 0x80069F20..0x80069FC0: a
 * player's car has reached the pit lane, so the pit crew takes over.
 * Evidence: docs/track-geometry-source.md. */

#define entry_pending(player) (*(s8 *)(0x8020fbccu + (u32)(s32)(player)))
#define pit_updates S32_AT(0x80229c84u)
#define pump_voice pit_voice                    /* first argument of its sound, unused_pull_away_pitch */

void start_pit_display(s32 player);     /* resets the pit display */

__attribute__((noinline, section(".recomp_patch")))
void start_pit_stop(s32 player_argument) {
    const s16 player = (s16)player_argument;
    RaceTime *const clock = &pit_clocks[player];
    entry_pending(player) = 1;
    start_pit_display(player);
    clock->field[3] = 0;
    clock->field[2] = 0;
    clock->field[1] = 0;
    pump_voice = 62;
    pit_updates = 0;
}
