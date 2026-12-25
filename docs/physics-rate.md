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
| Rest speed | Below sqrt(0.1) the car stops | Threshold divided; see [Thresholds](#thresholds) |
| Tire | Removes `min(slip, grip)` | See [Tires](#tires) |
| Steering angle of the front wheels | Changes once an update | Reached with the last step; see [Steering](#steering) |
| Front self-steer | 0.05 | Shared |
| Rolling drag | 0.15 front, 0.225 rear | Shared |
| Drive, wheel spin and engine braking | Added to the wheel velocity | Shared |
| Brakes, brake release drag, engine limit | Ask the wheel for a slower rate | Slip scaled like the tire's |
| Brake lock, below rate 2000 | A state | Unchanged |
| Wheel rate read by the engine | Holds this wheel's whole push | Half of the earlier pushes and their drag added; see [Engine rate](#engine-rate) |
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
| Reach of a wheel, 8 units above the road | Beyond it for every wheel, the car takes off | Take-off divided; see [Crests](#crests) |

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
| Stuck car test, 0.2 units | Compared with speed gained since the last contact | Threshold divided; see [Thresholds](#thresholds) |
| Push of 8 units, back-off of 150 units | An event | Unchanged |

A car that leans on a wall for several steps meets the friction cap of 0.3 and the
scrape cap of 4 more often. That difference remains.

### `car_contact.c`

Unchanged. `func_800657CC` runs once, after every car has moved.

## Four traps

The straight-line tests pass without any of these. Without the first two the car
spins in a long corner at 60 Hz, and sooner at 120 Hz. Without the other two it is
slow.

### Tires

An original tire removes all slip up to `grip`, in one update. Comparing the slip
with `grip / n` looks right, but reaches full force at 1/n of the slip, so the
tire gets stiffer with n. A step instead removes `2 / (n + 1)` of the slip, and at
most `grip / n`. In a steady corner that keeps the average slip angle of the
original, and so the speed that a corner costs.

A step therefore lets go at `grip * (n + 1) / 2n`. The share of slip that remains,
which decides wear, marks, smoke, rumble and telemetry, counts from that point:
`beyond / (beyond + grip)`. One update of one step gives the original's
`(slip - grip) / slip`.

### Weight

The game finds the load on each axle from the last velocity change, seen from
where the car points now. In a corner the car has turned since, so part of the
sideways change looks like acceleration and puts weight on the rear tires. The
original's stability depends on this lag of one update. A step turns less, so the
port turns the stored change back by the rest of the update's yaw.

### Steering

The steering angle changes once an update. The original's front tires answer that
change once. If every step sees the whole change, the tires answer it again in each
step, and each answer costs speed. A held corner does not show this. A straight does,
because a driver corrects by a degree or two all the time: near top speed such
corrections cost a third more speed at 120 Hz.

So the front wheels turn a part of the change in each step and reach the new angle
with the last one. The first wheel part still holds the angle of the update before,
so this needs no memory of its own.

### Crests

A wheel within 8 units of the road counts as on it, and the car is set back down. Over
a crest the original's car rises more than that in one update and takes off. A step
lifts it only a part of the way, so with the whole reach every step sets it down again:
at 120 Hz cars never left the road, and scrubbed off speed where the original flies.

A step therefore takes the car off when it lifts every wheel by more than `8 / n`,
without the stroke of the suspension. The car then stays off while the road drops away
faster than it falls. As soon as they close, it lands within the whole 8 units, as in
the original.

## Engine rate

The engine reads the wheel rate once an update. The original stores it after this
wheel's whole push and before the tires share it with the car. After the last of n
steps, the first n - 1 pushes are already in the car's velocity, but as a mean over
four wheels, of which two are driven. So half of them is missing, and the rolling
drag of those steps has been taken too early. The port adds both. Without that the
engine reads too little; with the whole push instead of half it reads too much.

## Thresholds

Velocity is always per update, but two thresholds compare it with what the car
*gained* since the last test. A step gains 1/n, so the threshold is divided.

- **Rest speed.** With the whole threshold a car at 60 Hz stands still on 6%
  throttle where the original rolls off. With the divided one it starts on the same
  throttle, and a coasting car stops within one update of the original.
- **Stuck car.** A contact takes away the speed into the wall. A car that keeps
  pushing has gained only one step of it at the next contact. In a test of steady
  pushes the divided threshold gave the original's number of back-offs at every
  throttle up to 40%; the whole one missed a back-off at 120 Hz. At full throttle the
  counts differ from the original, and are the same with both thresholds.

## Measurements

The same inputs in the real game at each rate, on Linux with the headless
renderer:

~~~text
python tools/compare_physics_rates.py
~~~

| launch | 30 Hz | 60 Hz | 120 Hz |
| --- | ---: | ---: | ---: |
| seconds to 50 | 2.10 | 2.13 | 2.17 |
| seconds to 100 | 3.47 | 3.47 | 3.50 |
| seconds to 150 | 5.50 | 5.50 | 5.53 |
| seconds to gear 2 | 3.13 | 3.17 | 3.20 |
| seconds to gear 3 | 5.03 | 5.07 | 5.10 |
| seconds to gear 4 | - | - | - |
| speed after 5 s | 140 | 140 | 139 |
| distance after 5 s | 9484 | 9384 | 9259 |

| brake | 30 Hz | 60 Hz | 120 Hz |
| --- | ---: | ---: | ---: |
| speed at the brakes | 159 | 159 | 158 |
| seconds to stop | 1.03 | 1.03 | 1.03 |
| stopping distance | 2799 | 2836 | 2839 |

| corner | 30 Hz | 60 Hz | 120 Hz |
| --- | ---: | ---: | ---: |
| speed at turn-in | 115 | 114 | 113 |
| yaw rate, degrees a second | 81.7 | 81.4 | 81.3 |
| sideways acceleration, units/update2 | 5.37 | 5.33 | 5.28 |
| speed at the end | 124 | 123 | 122 |

| wall | 30 Hz | 60 Hz | 120 Hz |
| --- | ---: | ---: | ---: |
| seconds to the wall | 0.80 | 0.80 | 0.83 |
| speed before | 134 | 133 | 133 |
| speed 10 updates later | 107 | 111 | 110 |
| velocity change at the hit | 77.5 | 78.1 | 74.5 |

The field test runs the computer cars of all six circuits for 110 seconds:

| field | 30 Hz | 60 Hz | 120 Hz |
| --- | ---: | ---: | ---: |
| cars that finished a lap | 26 of 30 | 28 of 30 | 25 of 30 |
| spins | 17 | 15 | 27 |
| mean speed | 204.9 | 206.3 | 200.0 |
| drift angle, median | 0.20 | 0.11 | 0.13 |
| drift angle, 95th percentile | 1.56 | 1.37 | 1.64 |
| cars compared, all | 24 | 24 | 24 |
| mean lap, seconds, all | 60.31 | 59.55 | 60.83 |
| median lap, seconds, all | 56.73 | 56.50 | 57.72 |
| cars compared, without a spin | 9 | 9 | 9 |
| mean lap, seconds, without a spin | 48.16 | 49.79 | 49.17 |
| median lap, seconds, without a spin | 40.66 | 41.09 | 41.59 |

Cars are compared only when they finished the lap at every rate. One race is a small
sample, because one contact changes the rest of it. The spins at 120 Hz are one such
result: six more races on circuits 3 to 5 with other cars gave 35 with the present code
and 29 without its steering and take-off rules, at the same mean speed and laps.

A test driver that follows a recorded human line gives a cleaner comparison. It holds
full throttle, brakes for the same corners and steers for the line. It is not part of
the repository. Flying and standing laps, mean in seconds:

| circuit | 30 Hz | 120 Hz | difference |
| --- | ---: | ---: | ---: |
| 1 | 43.7 | 45.0 | 3% |
| 2 | 60.1 | 61.1 | 2% |
| 3 | 62.6 | 63.1 | 1% |

The arcade countdown is not part of the physics. It takes the same time at every rate, so
a car that is slower at 120 Hz has less time left. For the original's balance use 30 Hz.

`tests/test_physics_rate.cpp` drives one car on a flat plane. It holds launch, gear
shifts, coasting, falls, held corners, slides, small steering corrections, flights over a
crest and wall hits near the 30 Hz result.

Known differences at 60 and 120 Hz:

- A start is late by one update at 60 Hz and two at 120 Hz: 0.03 and 0.07 seconds.
  The original halves the torque until the engine passes its idle speed, and the car
  reaches that later. The gap does not grow.
- Full braking from 154 units takes 7 to 9% more distance in that test. Weight
  moves off the rear tires within the first update instead of after it, and the
  wheels lock one update later.
- Pace on a fast, bumpy straight is up to 2% lower at 120 Hz. The suspension moves more
  between two updates there. The cause of the loss is not fully known.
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
