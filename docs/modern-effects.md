# Modern effects

`modern_vfx` (Enhancements, Scenery and effects) is `Original` or `Modern`. Original is
the default and leaves the game's smoke and tire marks as they are. Modern replaces them
and adds sparks and flames. It changes live.

| Effect | When | Look |
| --- | --- | --- |
| Exhaust flames | A gear change above 6,500 rpm, or the throttle drops from over 60 to under 30 percent there | Two pipes, five updates long. They glow. |
| Wall sparks | A corner of any car touches a wall | Up to 16 streaks for each corner and update. They fall, bounce and glow. |
| Tire smoke | A tire slides or spins hard on asphalt | Soft white puffs. A third as much on a wet road, darker at night and in tunnels. |
| Dust | A car drives on loose ground faster than 25 km/h | Soft brown puffs |
| Tire marks | A tire is near its limit on asphalt, or beyond it | Faint first, then dark. The last 2,048 pieces stay until the race ends. |

All cars have all effects. A computer car further than 60 metres from every player has
only sparks, so that it does not use up the limits below.

Every tire slips in a fast corner. In three recorded drives on Circuits 1 and 3 the player's slip was
above 0.12 for 18 to 25 percent of the time, above 0.8 for 5 to 8 percent and almost never above
0.96, where the original starts. Marks start at 0.75 and smoke at 0.82, or at a wheelspin
of 1 and 2. Both start from nothing.

## Parts

- [lambo_vfx.cpp](../src/lambo_vfx.cpp) is the simulation and the geometry. It has no
  clock and no random source: the same race gives the same picture.
- [lambo_vfx_runtime.cpp](../src/lambo_vfx_runtime.cpp) reads the
  [telemetry](physics-telemetry.md) of the players, the same values of the computer cars, the car records and the camera, and writes one
  display list for each view. [The rain code](rain.md) puts that list into the frame.
- Two [guest calls](guest-host-seams.md) help. `lambo_original_effects` asks whether
  the game draws its own smoke and marks. `lambo_wall_touch` reports a corner at a wall.

One update runs for each new telemetry sample, so a paused race stands still. The title
screen's demo always has the original effects.

## Limits that hold

| | 1 player | 2 players | 3 or 4 players |
| --- | ---: | ---: | ---: |
| Puffs in a view | 160 | 80 | 40 |
| Sparks in a view | 120 | 60 | 30 |
| Mark pieces in a view | 384 | 192 | 96 |

Each view and graphics task has one block in the guest heap, sized for these numbers and
kept for the session. The lists use RT64's vertex slots 32 to 94, so the game's own
vertices stay, and they put back every state that they change.

The flame uses the car's own four matrices and moves with it between two updates. Its
place comes from the size of the car's model.

## What is missing

- At most eight cars have a flame in one view.
- Smoke has no light from lamps, and smoke, sparks and marks move once an update, not
  once a displayed frame.
- The place of the exhaust pipes was looked at on one car. On other cars it follows the
  size of the body.

## Checks

~~~text
ctest --test-dir build -R "lambo_(modern_vfx|game_flow_seams|smoke|skid)" --output-on-failure
python tools/show_feature.py scenarios/modern-vfx.json
python tools/show_feature.py scenarios/rival-trails.json
~~~

The test runs 3,600 updates with full pools, then six races through emulated memory. It
checks budgets, vertex slots, balanced states, heap use, pauses and restarts. The
scenario shifts at the limiter, slides and scrapes a wall. It counts each effect in the
log and compares the same moments with `Original`.
