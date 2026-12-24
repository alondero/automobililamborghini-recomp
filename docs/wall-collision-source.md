# USA wall collision source replacement

Status: **Implemented**. [guest/wall_collision.c](../guest/wall_collision.c)
replaces the complete function `func_8005AC84`, runtime
`0x8005A084..0x8005DA60`, body SHA-256
`dad9f591ba4dcc852f8be93291ab46c1a844b730303d8e557b95dc4bcf69db73`. The last two
words of the range are zero padding.
The shared oracle method, host seams, game runs, limits and record layouts are in
[race core source](race-core-source.md).

## What it does

The game calls it on the game thread for one vehicle, from `0x80016E2C`. It tests
the car's four corners against the walls of its sector. `func_8005A7B0` makes
each test and returns the wall point and direction.

With one corner touching, it:

1. moves the car's center to at least 135 units from the wall and turns the car
   so the corner rests on it;
2. plays the impact sound and requests rumble, by impact speed and distance;
3. reflects the velocity, slows it along the wall and spins the car.

With two or more, it lines the car's side up with the wall and slides along it.
Friction grows with the impact speed up to 0.3.

A slow car that keeps pushing nose first into a wall is stuck. Below speed 20 it
moves back 150 units and turns toward the next waypoint. The turn depends on the
difficulty and the surface under the wheels. Computer cars also halve their
steering while they touch a wall.

## Original behavior kept on purpose

- For a side impact, the original stores the Z distance to the camera over the X
  distance. The hearing range and pan then use a Z value left by earlier code.
- The rumble amount uses the shared halfword `0x80098830`, which also holds
  other working values.

The original behavior needs no host call. The function reports impacts to the
[telemetry](physics-telemetry.md) and has an opt-in
[softer response](physics-rate.md#handling-options). Its 106 hooks were all references to relocated
race tables. [Rumble](rumble-triggers.md) describes how the requests reach a
controller.

## Verification

~~~text
cmake --build build --target lambo_wall_collision_parity_tests
ctest --test-dir build -R lambo_wall_collision_parity --output-on-failure
python -m unittest tests.test_race_core_evidence
~~~
