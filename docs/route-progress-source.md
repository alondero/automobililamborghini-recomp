# USA waypoint progress source replacement

Status: **Implemented**. [guest/route_progress.c](../guest/route_progress.c)
replaces the complete function `func_80028250`, runtime
`0x80027650..0x800291CC`, body SHA-256
`a6ab0d97c8ee07f02be7b1cc0536d2c5056dd30721e35649eff217d501a28a3b`.
The shared oracle method, game runs, limits and record layouts are in
[race core source](race-core-source.md).

## What it does

The [vehicle update](vehicle-source.md) calls it from six places on the game
thread. It works on the vehicle in `0x80098398` and the racer in `0x800CE6AA`.
It has no arguments.

1. Compare the car's position with its waypoint. If the car has passed a
   waypoint, move the racer one forward or back, across routes if needed.
2. In the race direction, report the waypoint's event to the
   [track triggers](track-triggers-source.md). The event counts only at the
   furthest waypoint so far.
3. In the wrong direction, warn a player with a notice and a sound. Going back
   over the finish line also takes a checkpoint lap away.
4. Keep the tunnel flag.
5. Measure the position along and across the road, and the lap percentage.
6. If a player is far from the road, look for a nearby pit lane, up to 30
   waypoints in.

## Original behavior kept on purpose

Finding a pit lane adds 10 updates to the wrong-way delay near the start of a
route, but sets it to 10 near the end.

## Unreachable outcomes

At `0x80027BC8` and `0x8002816C` the original tests the race direction again
inside a branch that already depends on it. The source leaves out the code
behind the other outcome.

## Verification

~~~text
cmake --build build --target lambo_route_progress_parity_tests
ctest --test-dir build -R lambo_route_progress_parity --output-on-failure
python -m unittest tests.test_race_core_evidence
~~~
