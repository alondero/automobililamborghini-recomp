# Input recordings

Files here are versioned, run-length encoded effective N64 controller traces for
the automated game harness. See [the harness guide](../docs/automation-harness.md)
for the format, recording command, and replay limitations.

`harness-smoke.jsonl` is a synthetic mechanism test, not a driven lap. Name real
fixtures by circuit, mode, car, and purpose so their required starting conditions
remain obvious, for example `circuit-1-time-trial-car-0.jsonl`.

`harness-one-frame-a.jsonl` is the phase-boundary regression: its sole A-button
frame must be verified in guest RAM and pass through one complete dispatcher
update before EOF can stop the process.

`sky-turning-smoke.jsonl` accelerates and steers left and right to exercise sky
scrolling. Run `scenarios/sky-turning-smoke.json` with RT64. Completion verifies
input and rendering progress; the projection and panorama host tests provide
the motion/coverage assertions. This trace is not a completed lap.

`menu-to-race-smoke.jsonl` starts in menu state 6 and confirms the default
single-race selections using Start/A pulses, without a warp. Its RT64 scenario
regresses menu assets being replaced while a previous graphics task still uses
them. It is a transition/progress check, not a driven lap or sky-motion oracle.

`showroom.jsonl` starts in menu state 6, goes to the car screen, revs the engine, turns the
camera, looks closer, changes the paint, and then starts an arcade race and holds the
accelerator. It was put together by hand from `menu-to-race-smoke.jsonl`. See
[Showroom](../docs/showroom.md).

`circuit-1-restart-and-finish.jsonl` is the first 400 frames of
`circuit-1-time-trial-car-0.jsonl`, one neutral frame for the restart, and then that whole
recording again. See [Quick restart](../docs/quick-restart.md).

`circuit-1-replay-and-photo.jsonl` is the first 700 frames of
`circuit-1-time-trial-car-0.jsonl`, then the pause menu, a replay with every camera and the
photo mode, and 120 more frames of the race. `circuit-1-stand-still.jsonl` never drives: a
ghost goes ahead, and then the replay opens. `circuit-1-lap.ghost` is that ghost, a lap of
0:43.76 in a time trial. See [ghosts and replay](../docs/ghosts-and-replay.md).

`circuit-3-right-turn.jsonl` drives circuit 3 through its first corners, which the mirror
turns into left ones. See [race modes](../docs/race-modes.md).

`steering-sweep.jsonl` holds the accelerator and steps the stick through small,
medium, full and reversed deflections with neutral gaps. Run it with
`LAMBO_STEERING_TRACE` to record the steering chain per update; see
[Steering response](../docs/steering.md). It is a mechanism trace, not a driven lap.

`pedal-brake.jsonl` drives with analog pedals and brakes with the button, the pedal
and one straight after the other. See [Analog brake](../docs/analog-brake.md). It is a
mechanism trace, not a driven lap.

`native-options-walk.jsonl` opens OPTIONS and each of the port's screens from the
START menu, steps choice and number rows with A, left and right, and leaves by
Back and DONE. Its scenario checks the logged option values and saves a frame of each screen. See
[Native option screens](../docs/native-options-menu.md).
