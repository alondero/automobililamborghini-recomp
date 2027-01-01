# USA engine, gearbox and fuel source replacement

Status: **Implemented**. [guest/engine_update.c](../guest/engine_update.c)
replaces the complete function `func_8002622C`, runtime
`0x8002562C..0x8002747C`, body SHA-256
`281682055d5314a1bb57b2641dbd1efc0bcbf47156d67706994bf751a596f027`.
The shared oracle method, host seams, game runs, limits and record layouts are in
[race core source](race-core-source.md).

## What it does

The [vehicle updater](vehicle-source.md) calls it on the game thread, from eight
sites, once a vehicle's inputs are ready. It takes no argument. The vehicle
index is s16 `0x80098398` and the channel is s16 `0x800CE6AA`. In order, it:

1. advances the misfire cycle of an empty tank;
2. finds the engine speed and force. In neutral or with the clutch down the
   engine revs freely. In gear the driven wheels set the speed, and the torque
   curve sets the force;
3. shifts an automatic gearbox;
4. burns fuel, warns a player below 30 percent and makes a computer car plan a
   pit stop;
5. updates the engine sound;
6. finds the car's track sector, runs the [physics body](vehicle-physics-source.md)
   and follows the ground;
7. sets wheel heights, steering and roll, and scrolls the body reflection.

Fuel burns only with pit stops on and before the racer finishes. It never falls
below 2 percent, where the engine starts to cut out. An automatic gearbox does
not shift up while the driven wheels spin faster than the car.

## Port features in this function

The original behavior needs no host call. The function asks the port for the
[physics rate and handling](physics-rate.md), repeats the tires and movement that
often, and publishes the [telemetry](physics-telemetry.md). Its 105 hooks were all references to relocated
race tables.

- At a higher [game rate](native-tick-rate.md) the first tick runs the engine, gears and fuel,
  and each tick moves the car by its share of the physics steps.
- [Engine audio](engine-audio.md) recognises the player's engine update by its
  arguments: voice 62 plus the player, pitch and volume flags, volume 18000 and
  pan `0xFF`. The parity test compares those arguments.
- The [car differences](CAR_DIFFERENCES.md) page explains the engine table row.

The four wheel parts are linked in the order 0, 1, 3, 2 for height. Roll uses
the order 0 to 3. The original does the same.

## Verification

~~~text
cmake --build build --target lambo_engine_update_parity_tests
ctest --test-dir build -R lambo_engine_update_parity --output-on-failure
python -m unittest tests.test_race_core_evidence
~~~
