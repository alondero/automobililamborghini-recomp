# USA track trigger source replacement

Status: **Implemented**. [guest/track_triggers.c](../guest/track_triggers.c)
replaces the complete function `func_8002AE94`, runtime
`0x8002A294..0x8002C77C`, body SHA-256
`691e50ab66ce44b47af5c362af3670c50bfb51695497b6901a7c74a613e32abe`.
The shared oracle method, host seams, game runs, limits and record layouts are in
[race core source](race-core-source.md).

## What it does

The game calls it on the game thread when the current car meets a trigger, from
`0x80027B5C`, `0x80027B88`, `0x80028100` and `0x8002812C`. The arguments are an
s16 event and an s16 flag that says whether the car crossed the line.

| Event | Meaning |
|---|---|
| 1 | Finish line |
| 5, 6 | Pit lane entry for computer cars, forward and reversed |
| 15 to 17 | Arcade checkpoints |
| 18, 19 | Pit box, forward and reversed |
| 20 to 25 | Turn sign for a player, from speed 61 |
| 26, 27 | Pit sign for a player |

Other events do nothing.

**Finish line.** In arcade it is a checkpoint until the last lap is complete. In
a single race or championship it finishes the race or announces the final lap.
With one or two players the race ends when all have finished. With more it ends
after three.

**Checkpoints.** The expected checkpoint adds time from a table by circuit,
checkpoint, difficulty and direction, plus `lambo_arcade_checkpoint_bonus()`:
zero on Hard, two seconds on Moderate and four on Easy. The finish line's own
checkpoint award uses the same bonus.

**Pit lane.** A computer car enters when it wants tires or fuel and a box is
free. There are two boxes for computer cars in a one-player race and one
otherwise. On Expert it stays out near the end while it holds its place and has
more than 12 percent fuel.

**Pit box.** The car is placed 1,000 units short of its box and rolls in. A
computer car that misses its box rejoins the circuit.

## Original behavior kept on purpose

A finish in a single race or championship files its time under the round before
the current one. The other finishes use the current round.

The function needs no host call. Its 102 hooks were all references to relocated
race tables. The pit service itself is in
[automatic pit stops](automatic-pit-stops.md).

## Verification

~~~text
cmake --build build --target lambo_track_triggers_parity_tests
ctest --test-dir build -R lambo_track_triggers_parity --output-on-failure
python -m unittest tests.test_race_core_evidence
~~~
