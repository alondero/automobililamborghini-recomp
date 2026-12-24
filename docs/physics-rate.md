# Physics rate and handling options

The original moves every car 30 times a second. Three opt-in settings change
that. With all of them off the port runs the original arithmetic, and the ROM
parity tests check it bit for bit.

| Setting | Values | What it changes |
| --- | --- | --- |
| `physics_rate` | **30**, 60, 120 | Steps of the car physics in a second, for every car. Experimental. |
| `handling` | **original**, grip, loose | Grip of human cars: 15% more or 15% less. |
| `glancing_walls` | **false**, true | Human cars lose less speed along walls. |

They are in Enhancements, under Physics, and apply at once.
`LAMBO_PHYSICS_RATE` overrides the rate for one run. The title screen's demo
always runs the original. An input replay does not store these settings: play it
back with the ones it was recorded with.

## Design

`func_8002622C` runs the engine, then the tires (`func_8001EC1C`), then movement
(`func_800170C4`), once for each car in an update. At 60 or 120 Hz
[`guest/engine_update.c`](../guest/engine_update.c) repeats the last two 2 or 4
times. The game update itself stays at 30 Hz.

Vehicle records keep their units: velocity, yaw and tilt are always per update.
A step divides only what it adds. The rest of the game, save states and mods
therefore see nothing new, and the rate can change during a race. The helpers are
in [`guest/physics_rate.h`](../guest/physics_rate.h). With one step each returns
its argument.

Four port words at `0x80901450..0x80901460` hold the log2 of the steps, the steps
left, the grip percentage and the wall option. The game thread sets them before
the steps of a car and clears them after, so a hook or a test that calls one body
on its own gets the original.

## Audit of the equations

*Shared* means that each of n steps adds 1/n. *Per update* means that only the last
step, or the code around the steps, does it.

### `vehicle_physics.c`

| Equation | Original, per update | With n steps |
| --- | --- | --- |
| Suspension damping | 0.32 on the ground, 0.45 in the air | `1 - (1 - loss)^(1/n)` |
| Suspension force and travel | Added to travel rate, then to travel | Shared. The rest zone of 2 is divided too. |
| Bump and droop stops, landing rumble | An event | Unchanged |
| Air drag | 0.0003 of the velocity | Shared |
| Rest speed | Below sqrt(0.1) the car stops | Threshold divided |
| Tire | Removes `min(slip, grip)` | See [Tires](#tires) |
| Front self-steer | 0.05 | Shared |
| Rolling drag | 0.15 front, 0.225 rear | Shared |
| Drive, wheel spin and engine braking | Added to the wheel velocity | Shared |
| Brakes, brake release drag, engine limit | Ask the wheel for a slower rate | Slip scaled like the tire's |
| Brake lock, below rate 2000 | A state | Unchanged |
| Wheel rate read by the engine | Holds a whole update's push | The missing part is added |
| Free wheels in the air | -40 front, 0.4 of the throttle rear | Shared |
| Tire wear | Added | Shared |
| Tire warning, smoke, throttle lift in wheel spin | A countdown or an event | Per update |
| Yaw damping in a drift | `1 ± 3.5 sin` | Shared |
| Facing | Turns by the yaw | Turns by yaw / n |
| Weight transfer | Velocity change of the last update | See [Weight](#weight) |

### `vehicle_motion.c`

| Equation | Original, per update | With n steps |
| --- | --- | --- |
| Gravity | 3 units | Shared |
| Position | Adds the velocity | Adds velocity / n |
| Vertical velocity | Height gained | Height gained × n |
| Body tilt | Turns by a stored angle | Turns by angle / n |
| New tilt angle | Between the last two ground normals | The same turn, scaled to an update |
| Fall limit of 151, landing below -40 | A state and an event | Unchanged |

The pitch and roll from `func_80037BC0` follow every step. With stale values the
tires drag.

### `engine_update.c`

Engine speed, gear shifts, the shift delay, fuel, sputter and sound all count
updates. They stay per update.

### `wall_collision.c`

| Equation | Original | With n steps |
| --- | --- | --- |
| Bounce, scrape and spin | Follow the speed into the wall | Unchanged: a contact is an impulse |
| Impact delay, steering of computer cars | A countdown, a halving | Per update |
| Stuck car test, 0.2 units | Compared with speed gained in an update | Threshold divided |
| Push of 8 units, back-off of 150 units | An event | Unchanged |

A car that leans on a wall for several steps meets the friction cap of 0.3 and the
scrape cap of 4 more often. That difference remains.

### `car_contact.c`

Unchanged. `func_800657CC` runs once, after every car has moved.

## Two traps

The straight-line tests pass without either of these. A long corner does not: the
car spins at 60 Hz, and sooner at 120 Hz.

### Tires

An original tire removes all slip up to `grip`, in one update. Comparing the slip
with `grip / n` looks right, but reaches full force at 1/n of the slip, so the
tire gets stiffer with n. A step instead removes `2 / (n + 1)` of the slip, and at
most `grip / n`. In a steady corner that keeps the average slip angle of the
original, and so the speed that a corner costs.

### Weight

The game finds the load on each axle from the last velocity change, seen from
where the car points now. In a corner the car has turned since, so part of the
sideways change looks like acceleration and puts weight on the rear tires. The
original's stability depends on this lag of one update. A step turns less, so the
port turns the stored change back by the rest of the update's yaw.

## Measurements

The same inputs in the real game at each rate, on Linux with the headless
renderer:

~~~text
python tools/compare_physics_rates.py
~~~

| launch | 30 Hz | 60 Hz | 120 Hz |
| --- | ---: | ---: | ---: |
| seconds to 50 | 2.10 | 2.10 | 2.10 |
| seconds to 100 | 3.47 | 3.43 | 3.43 |
| seconds to 150 | 5.50 | 5.47 | 5.47 |
| seconds to gear 2 | 3.13 | 3.10 | 3.10 |
| seconds to gear 3 | 5.03 | 5.03 | 5.00 |
| seconds to gear 4 | - | - | - |
| speed after 5 s | 140 | 141 | 141 |
| distance after 5 s | 9484 | 9489 | 9502 |

| brake | 30 Hz | 60 Hz | 120 Hz |
| --- | ---: | ---: | ---: |
| speed at the brakes | 159 | 159 | 159 |
| seconds to stop | 1.03 | 1.03 | 1.03 |
| stopping distance | 2799 | 2851 | 2877 |

| corner | 30 Hz | 60 Hz | 120 Hz |
| --- | ---: | ---: | ---: |
| speed at turn-in | 115 | 115 | 116 |
| yaw rate, degrees a second | 81.7 | 80.8 | 80.2 |
| sideways acceleration, units/update2 | 5.37 | 5.32 | 5.29 |
| speed at the end | 124 | 124 | 124 |

| wall | 30 Hz | 60 Hz | 120 Hz |
| --- | ---: | ---: | ---: |
| seconds to the wall | 0.80 | 0.80 | 0.80 |
| speed before | 134 | 134 | 134 |
| speed 10 updates later | 107 | 105 | 111 |
| velocity change at the hit | 77.5 | 75.8 | 76.0 |

The field test runs the computer cars of all six circuits for 110 seconds:

| field | 30 Hz | 60 Hz | 120 Hz |
| --- | ---: | ---: | ---: |
| cars that finished a lap | 26 of 30 | 28 of 30 | 29 of 30 |
| spins | 17 | 14 | 16 |
| mean speed | 204.9 | 210.2 | 206.3 |
| drift angle, median | 0.20 | 0.11 | 0.13 |
| drift angle, 95th percentile | 1.56 | 1.04 | 1.04 |
| cars compared, all | 25 | 25 | 25 |
| mean lap, seconds, all | 60.57 | 58.56 | 59.62 |
| median lap, seconds, all | 57.37 | 56.01 | 56.44 |
| cars compared, without a spin | 9 | 9 | 9 |
| mean lap, seconds, without a spin | 48.70 | 48.71 | 49.34 |
| median lap, seconds, without a spin | 50.11 | 51.86 | 52.39 |

Cars are compared only when they finished the lap at every rate. One race is a small
sample, because one contact changes the rest of it. The numbers show no trend in
spins or clean laps, but do not prove that a rate has none.

`tests/test_physics_rate.cpp` drives one car on a flat plane. It holds launch, gear
shifts, coasting, falls, held corners, slides and wall hits near the 30 Hz result.

Known differences at 60 and 120 Hz:

- Full braking from 154 units takes 7 to 9% more distance in that test. Weight
  moves off the rear tires within the first update instead of after it, and the
  wheels lock one update later.
- Near the limit of the tires a small difference decides when a slide starts.
  Lap times change. Do not compare them with times set at 30 Hz.

## What blocks a game update of 60 Hz

- Cars update one after another, and the contact between cars runs after all of
  them. Cars can still pass into each other for up to one update.
- Race clocks, countdowns, the start lights and pit stops count updates.
- Throttle and steering ramps, gear shift delays and AI decisions are steps per
  update with no time in them.
- The camera, HUD, smoke, engine sound and rumble also assume 30 updates.

Each needs its own audit. Interpolated rendering already gives smooth motion; see
[interpolation](interpolation.md).

## Handling options

The original damps a drift only when the yaw and the slide have opposite signs.
Removing that damping made no measured difference in a test slide, so Loose lowers
the grip instead.

Softer walls removes only the speed into the wall. It halves the friction along
the wall and the turn that a corner hit gives the car.
