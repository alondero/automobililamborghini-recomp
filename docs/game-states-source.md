# USA main loop and game state source

Status: **Implemented**. The main game thread and the dispatcher it calls for each
game update are guest C. They were the last two bodies that joined the game's loop
to the port through generated hooks.

| Source | Symbol | Runtime entry | Size | Purpose | Updates | Calls | Branches |
|---|---|---|---:|---|---:|---:|---:|
| [boot_loader.c](../guest/boot_loader.c) | `BootLoadInitialAssets` | `0x80000564` | `0x176C` | Starts the game, then runs the message loop | 4,000 | 630,849 | 130 |
| [game_states.c](../guest/game_states.c) | `func_800028D0` | `0x80001CD0` | `0x828` | One game update: state, fade, end of the display list | 8,000 | 40,812 | 28 |

The last three columns count oracle cases, compared service calls and reached branch
outcomes. For the main loop a case is one boot and 24 turns of the loop. Every branch
outcome of both bodies is reached. The method and its limits are in
[race core source](race-core-source.md).

## What the main thread does

1. Starts the scheduler, the controller thread and their message queues.
2. Sets the menu, race and option defaults, and the clocks.
3. Looks for controllers and a Controller Pak, and chooses the first screen.
4. Submits one empty frame.
5. Repeats for ever: takes one scheduler message, then one controller message.

| Message | Action |
|---|---|
| Retrace | Counts it. Starts a game update when the scheduler can take another frame. |
| Frame completed | Steps the countdown and the race clocks, unless the game is paused. |
| Reset button | Stops the sound and the rumble. |
| Controllers read | Turns the pads into buttons, and asks for the next read. |

A second frame may be started while one is still being drawn, but only when the last
frame took two retraces or more.

In a race at a higher [game rate](native-tick-rate.md), the thread also runs the ticks of an
update between two retraces, each with a controller read of its own. The clocks then step
at the end of an update, because there is more than one frame in it.

`func_800028D0` reads the state word at `0x800CE6AC`. The
[race frame source](game-flow-source.md#place-in-the-top-level-dispatcher) describes
states 7 and 8.

## Host calls

All of these run on the game thread. The natives are in
[lambo_frame_seams.cpp](../src/lambo_frame_seams.cpp), and the two clock questions in
[lambo_cheats_runtime.cpp](../src/lambo_cheats_runtime.cpp).

| Call | Identity | When | Replaces a hook at |
|---|---|---|---|
| `lambo_mod_boot()` | `0x8F0000BC` | First, before the game sets anything | `0x80000564` |
| `lambo_flow_seam(TASK_BEGIN)` | `0x8F000058` | A new frame has its task slot | `0x8000102C` |
| `lambo_is_countdown_frozen()` | `0x8F0000C8` | Before each step of the countdown | `0x80001558` |
| `lambo_is_race_clock_frozen()` | `0x8F0000CC` | Before each step of a race or lap clock | `0x800015DC`, `0x80001754` |
| `lambo_pads_read()` | `0x8F0000C0` | The pads have been read and not used yet | `0x8000193C` |
| `lambo_main_loop_wait()` | `0x8F0000C4` | Both queues have been polled | `0x80001CA4` |
| `lambo_frame_begin()` | `0x8F0000B0` | Before the state word is read | `0x80001CD0`, `0x80001CD4`, `0x80001CD8` |
| `lambo_launch_option(option)` | `0x8F000134` | Once for each choice of a race that the warp starts | none |
| `lambo_music_refresh()` | `0x8F00018C` | Each update that is not skipped | none |
| `lambo_frame_run()` | `0x8F000138` | The update will run | the same three |
| `lambo_skip_copyright_screen()` | `0x8F000174` | State 3 is about to open the copyright screen | none |
| `lambo_car_card()` | `0x8F0000B4` | Before the two closing display list commands | `0x80002480` |
| `lambo_frame_end()` | `0x8F0000B8` | The frame has been submitted | `0x800024E8` |

A nonzero answer to `lambo_skip_copyright_screen()` stops the music, clears
`race_circuit` and changes state 3 to state 5 in the same update. The title
screen's own setup reloads the menu data, scene and timers, so the copyright
screen is not needed. The option is off by default.

An update starts in this order:

1. `lambo_frame_begin()` handles a pending reset, then a [quick race](quick-race.md) or a
   developer warp, then a [quick restart](quick-restart.md). It returns an order from
   [launch_request.h](../guest/launch_request.h): run, skip, launch or restart.
2. For a launch, the guest starts the race. See below. For a restart, it does what RESTART
   in the pause menu does.
3. The guest waits before a race loads. State 7 replaces memory that queued menu
   frames still use, so the update is skipped until they are drawn. The main loop
   keeps receiving their completion messages. See [sky panorama](sky-panorama.md).
4. `lambo_frame_run()` captures or restores a save state, then runs replay, the
   measurement traces and the mod frame event.

[tests/test_frame_seams.cpp](../tests/test_frame_seams.cpp) checks the host half of this order, and that the driving assists see the pads before a replay does.

The main thread also calls the runtime's message and thread functions, through their
`_recomp` register adapters at `0x8F0000D0` to `0x8F0000E0`.

## The race launch

`launch_race()` in [game_states.c](../guest/game_states.c) is the only code that
starts a race for the port. The host decides when, and checks the ranges
([lambo_warp.c](../src/lambo_warp.c)); the guest owns every store and the order.

1. Difficulty, direction and the first player's gearbox, unless the request keeps the player's choice. The
   direction goes to the current race and to all eight rounds.
2. Players, viewport 1, race mode, round 0, and the circuit and laps of round 0.
3. It stops the music and the sound effects, while the old state is still set.
4. The requested model for each player.
5. State 7. The game's own race setup does the rest.

[tests/test_race_launch.cpp](../tests/test_race_launch.cpp) checks each store, that
nothing else changes, and the wait after it.

## A restored save state replaces the stack

A save state holds all of guest RAM, including the stack of the thread that restores
it. The state may come from another build of the port, whose functions have other
stack frames. A value that a caller of `lambo_frame_run()` kept on its stack would
come back changed.

So both outer functions keep no value across a call. The main loop returns from its
message handler before it calls `func_800028D0()`. The parity tests fill the stack
with garbage at that point in some of the cases.

A frame pointer saved on that stack would be lost too, so
[the guest build](../scripts/build_guest_patches.py) turns it off for every compiler.

## Original behavior kept on purpose

- When every pad may drive the menus, the original asks only for the first port's
  "stick acts as buttons" setting, and applies the answer to all four pads.
- The loop counters stay in their fixed globals. Other functions read them.
- A frozen clock still runs its rollover, warning and zero checks. The old hooks put
  the previous value back at the same place.

## Limits

The oracle supplies the messages, the pads and the Controller Pak. It does not test
timing between threads, scheduling or a real reset button.
