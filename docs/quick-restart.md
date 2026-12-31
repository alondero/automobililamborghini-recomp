# Quick restart

Status: **Implemented**. Off by default.

## For players

Turn it on in F1 settings, **Enhancements**, **Races**, **Quick restart**.

- The pause menu has RESTART in every race. The original game has it in a championship only.
- The results of a single race have RACE AGAIN beside DONE.
- Ctrl+R on a keyboard restarts at once.

The race starts again from the countdown with new fuel and tyres. The computer cars can be
other models than before. A championship keeps its points.

An arcade round that you have already won cannot be restarted, because it has already paid
out its time.

RACE AGAIN skips the save that DONE makes. The game keeps the new records and saves them
the next time it saves.

## How it works

`restart_race()` in `guest/game_flow.c` does what RESTART does in the original: it stops the
sound and enters the race state, and the game's own race setup builds everything new. No
menu is loaded. The pause menu, the results screen (`guest/native_options.c`) and the main
dispatcher (`guest/game_states.c`) call it. `src/lambo_quick_restart.cpp` decides when a
request may run. When another race starts first, for example from the quick race page, a
waiting request is dropped.

A championship counts its round up during setup, so its restart counts down first. The other
modes do not count there.

## Checks

~~~text
ctest --test-dir build -R "lambo_quick_restart|lambo_frame_seams|lambo_game_flow"
python tools/run_game_scenario.py scenarios/quick-restart.json
python tools/run_game_scenario.py scenarios/quick-restart-finish.json
~~~

The first scenario restarts one race five times. The second restarts a race during the first
lap and then drives it to the finish, with input that was recorded in a race that was never
restarted. After each restart the port writes a line with
the lap, the race clock, the fastest car, the fuel, the most worn tyre, the distance between
each car and its first place on the grid, the objects in use and the time that it took.
`LAMBO_QUICK_RESTART_AT` lists the updates at which a test run restarts.
