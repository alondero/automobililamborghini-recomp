# Game rate: 60 and 120 updates a second

Status: **Implemented**. It is off until you turn it on. Turned off, the port runs the
original 30 updates, and the ROM parity tests check them bit for bit.

## For players

Open F1 settings, **Enhancements**, **Physics**, and set **Game rate**:

| Choice | What happens |
| --- | --- |
| Original | The game moves 30 times a second. |
| 60 Hz | The game moves 60 times a second, and draws each of them. |
| 120 Hz | The cars move 120 times a second. The game draws 60 pictures a second. |

A higher rate answers the controls sooner, and cars no longer sink into each other before
they bounce. Races take as long as before: the clock, the countdown, pit stops and lap
times keep their speed.

It needs a faster computer, because the game builds twice as many pictures. If the pictures
come late, choose Original. Frames between two updates are still added for a faster screen.

Records and ghosts of each rate are kept apart. The setting applies at once. The title
screen's demo, the flight to the starting grid, the pause menu, replays and the menus always
run at the original rate.

`native_tick_rate` in `graphics.json` holds 30, 60 or 120. `LAMBO_NATIVE_TICK_RATE`
overrides it for one run.

## Design

An update of 1/30 of a second stays the unit of the game. At a higher rate its work is spread
over 2 or 4 *ticks*:

| When | What |
| --- | --- |
| First tick | Engine and gears, computer drivers, waypoints, pit stops |
| Every tick | Read the controllers; throttle, brakes and steering; move the cars; car-to-car contact |
| Last tick | Sounds, smoke, skid marks, ranks, pause menu, race phase, race clocks, counters of the race display |

Everything that counts updates therefore keeps its length exactly: the countdown, shift
delays, pit gauges, the cooldowns of the computer drivers, messages, rumble. None of them had
to be rescaled. A change that ramps, such as 10% of throttle an update, is shared by the
ticks, and the shares add up to the original's change.

The cars use the steps of the [physics rate](physics-rate.md), which is at least the game
rate. A computer car decides once an update, so its ticks are exactly the steps that it would
take with that physics rate alone: the test compares the bits.

Three things differ between a step and a tick:

- What one step leaves for the next is kept with each car, because another car moves between
  two ticks.
- A player steers at every tick. The original steers in whole degrees. At 120 Hz a tick's
  part is often less than one, so the front wheels also keep the fraction. They turn as fast
  as the original's, and stop at the same whole degree.
- Height, slope and road contact are still found once an update, by the last step. The
  picture of an earlier tick shows the car at the height and with the slope of the road under
  its wheels there. A car with fewer than four wheels down goes on with its speed instead.

[`guest/native_ticks.c`](../guest/native_ticks.c) decides when a tick runs. The console's
retrace comes 60 times a second and the sound depends on it, so it stays. At 60 Hz each
retrace has one tick. At 120 Hz it has two, and the host tells when half the time to the next
retrace has passed. A late tick is made up for, up to one update. When the renderer is
behind, the picture between two updates is left out, and the game keeps its speed.

Code of the port that runs once a picture, such as the camera, tire effects and the ghost,
asks `lambo::ticks::share()` how much of the update has passed.

| Part | Where |
| --- | --- |
| The state of an update, shares of a change | `guest/native_ticks.h` |
| When a tick runs, heights between updates | `guest/native_ticks.c` |
| Main loop and controllers | `guest/boot_loader.c` |
| One tick of a race | `run_race_tick()` in `guest/game_flow.c` |
| Controls | `guest/vehicle_update.c` |
| Steps of a car | `guest/engine_update.c` |
| Half retraces, share of the picture, pace of the renderer | `src/lambo_native_ticks.cpp` |

The guest asks the host `lambo_half_retrace()`; see [host calls](guest-host-seams.md). Its
words are in [race fields](race-fields.md).

## Records, ghosts and recordings

A rate other than 30 belongs to the course of a record or a ghost, as the physics rate does.
The game's own records are those of 30 Hz. A lap or a race with more than one rate has no record
and no ghost; see [Race modes](race-modes.md#records).

A recording of the controllers, a ghost and a replay hold one frame for each whole update. So
a recording made at 60 or 120 Hz does not repeat the race to the bit.

## Measurements

`lambo_native_tick_rate` runs the recovered driving code on a flat road, and two cars that
meet at many angles:

| | 30 Hz | 60 Hz | 120 Hz |
| --- | ---: | ---: | ---: |
| Seconds to 150 km/h | 5.10 | 5.13 | 5.13 |
| Braking distance | 5890 | 5981 | 6025 |
| The car turns after the stick, at most | 33.3 ms | 16.7 ms | 8.3 ms |
| Cars sink into each other, mean | 40 cm | 20 cm | 11 cm |
| The same, deepest | 119 cm | 57 cm | 29 cm |
| Highest energy after a touch, of that before | 0.94 | 0.97 | 0.99 |

The yaw rate of a held corner stays within 2%. The time to the screen comes on top of the
time in the third row.

`tools/compare_physics_rates.py --native` drives the same inputs in the real game:

| | 30 Hz | 60 Hz | 120 Hz |
| --- | ---: | ---: | ---: |
| Seconds to 150 km/h | 5.50 | 5.50 | 5.53 |
| Distance after 5 s | 9484 | 9419 | 9331 |
| Stopping distance | 2799 | 2836 | 2840 |
| Yaw rate in a corner, degrees a second | 81.7 | 81.7 | 81.7 |
| Velocity change at a wall | 77.5 | 75.7 | 77.2 |
| Spins in a race of 16 cars | 17 | 18 | 14 |

`tools/verify_native_ticks.py` races one lap on each of the six circuits, and the port drives:

| Circuit | 30 Hz | 60 Hz | 120 Hz |
| --- | ---: | ---: | ---: |
| 1 | 64.97 s | 64.93 s | 64.77 s |
| 2 | 102.97 s | 103.10 s | 102.97 s |
| 3 | 110.97 s | 110.90 s | 110.90 s |
| 4 | 146.23 s | 146.20 s | 146.07 s |
| 5 | 134.60 s | 134.97 s | 134.30 s |
| 6 | 164.57 s | 164.60 s | 164.43 s |

In each of them the car moves off in the same update, the 126th, and the race ends with its
results. The lap clock of a time trial shows two sixtieths for every update at every rate.

In a race of seven laps the computer cars drove into the pits 9, 8 and 7 times. At every rate
they stood there for about 40 updates when they needed little, and for 160 to 255 otherwise.

## Limits

- The suspension moves once an update, by up to 1.4 cm. A picture in between does not show it.
- A player's own pit stop was not driven at a higher rate. Its code runs once an update, in
  the first tick.
- Speed on weak hardware, and the delay from a controller to the screen, were not measured.
