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

Not everything in those two functions gains from shorter steps. Whatever reacts to
the road or to the last whole update stays at one an update, exactly as in the
original:

| When | What |
| --- | --- |
| First step | Weight transfer, suspension, the engine's push on the rear wheels, wheel spin |
| Every step | Tire grip and slip, yaw, brakes, drag, movement along the road, walls |
| Last step | Gravity, road contact, take-off and landing, body tilt |

Vehicle records keep their units: velocity, yaw and tilt are always per update.
A step divides only what it adds. The rest of the game, save states and mods
therefore see nothing new, and the rate can change during a race. The helpers are
in [`guest/physics_rate.h`](../guest/physics_rate.h). With one step each returns
its argument.

Ten port words at `0x80901450..0x80901478` belong to it. The first four hold the
log2 of the steps, the steps left, the grip percentage and the wall option. The game
thread sets them before the steps of a car and clears them after, so a hook or a test
that calls one body on its own gets the original. The other six carry the engine's
push, the wheel spin and the direction of the car from the first step to the others.
The original's one step does not write them.

## Audit of the equations

*Shared* means that each of n steps adds 1/n. *Per update* means that one of the
steps, or the code around them, does the whole of it.

### `vehicle_physics.c`

| Equation | Original, per update | With n steps |
| --- | --- | --- |
| Suspension, bump and droop stops, landing rumble | Follow the load and the road | Per update |
| Air drag | 0.0003 of the velocity | Shared |
| Rest speed | Below sqrt(0.1) the car stops | Threshold divided; see [Thresholds](#thresholds) |
| Tire | Removes `min(slip, grip)` | See [Tires](#tires) |
| Steering angle of the front wheels | Changes once an update | Most at once, all of it by the last step; see [Steering](#steering) |
| Front self-steer | 0.05 | Shared |
| Rolling drag | 0.15 front, 0.225 rear | Shared |
| Drive, wheel spin and engine braking | Power over wheel speed, added to the wheel velocity | Worked out per update, then shared; see [Engine push](#engine-push) |
| Brakes, brake release drag, engine limit | Ask the wheel for a slower rate | Slip scaled like the tire's |
| Brake lock, below rate 2000 | A state | Unchanged |
| Wheel rate read by the engine | Holds this wheel's whole push | Half of the earlier pushes and their drag added; see [Engine rate](#engine-rate) |
| Free wheels in the air | -40 front, 0.4 of the throttle rear | Shared |
| Tire wear | Added | Shared |
| Tire warning, smoke, throttle lift in wheel spin | A countdown or an event | Per update |
| Yaw damping in a drift | `1 ± 3.5 sin` | Shared |
| Facing | Turns by the yaw | Turns by yaw / n; its length is kept, see [Direction](#direction) |
| Weight transfer | Velocity change of the last update | See [Weight](#weight) |

### `vehicle_motion.c`

| Equation | Original, per update | With n steps |
| --- | --- | --- |
| Position along the road | Adds the velocity | Adds velocity / n |
| Gravity, height and vertical velocity | 3 units an update, then the road | Per update |
| Body tilt | Turns by a stored angle | Per update |
| Road contact, take-off, landing | Every wheel 8 units above the road | Per update; see [Road contact](#road-contact) |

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

## Traps

A short straight-line test passes without any of these. Without the first two the car
spins in a long corner at 60 Hz, and sooner at 120 Hz. Without the others it has the
wrong pace.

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

The game finds the load on each axle from the velocity change of the last update, seen
from where the car points now. In a corner the car has turned since, so part of the
sideways change looks like acceleration and puts weight on the rear tires. The
original's stability depends on this lag of one update.

So the steps of an update add up their changes, and the next update's first step uses
the sum. A later step pushes from a direction that has already turned, which shortens
the lag. The port therefore turns its change back to where the car pointed when the
update began.

### Steering

The steering angle changes once an update. The original's front tires answer that
change once. If every step sees the whole change, the tires answer it more than once,
and each answer costs speed. A held corner does not show this. A straight does, because a
driver corrects by a degree or two all the time.

If the change is spread evenly over the steps, quick corrections cost too little
instead: down to half at 120 Hz. So a step holds back a quarter of the change, times the
part of the update that is still to come:

| Rate | Held back by each step |
| --- | --- |
| 60 Hz | 1/8, 0 |
| 120 Hz | 3/16, 1/8, 1/16, 0 |

In a model of four tires that hold, this gives the original's cost within 7% at both
rates, for corrections of one update to ten. The game's own code on a flat plane agrees
within 10% for corrections of one and of ten updates. The first wheel part still holds
the angle of the update before, so this needs no memory of its own.

### Road contact

A wheel within 8 units of the road counts as on it, and the car is set back down. Over
a crest the original's car rises more than that in one update and takes off. A step
lifts it only a part of the way, so steps that each look for the road set it down again.
At 120 Hz the car then follows the road down where the original flies, lands early, and
arrives at the next corner with other wheels on the ground. On circuit 1 the hairpin
after the long straight comes right after such a crest, and this cost half a second.

No smaller reach fixes this for every crest, so contact is decided once an update.

### Engine push

The engine sets its power once an update, and the push is that power over the speed of
the wheel. If each step divides by the speed that the earlier steps have gained, the push
is 1 to 3% smaller in the lower gears.

### Direction

The car's direction is a sine and cosine pair. Each turn multiplies it with a rounded
pair, which shortens it by about one part in 100 million. The game never corrects this.
The rolling speed of a wheel is measured along this pair, so a short pair makes every
tire seem to slip, and to drag. The original loses a little speed this way as a race goes
on. Four turns an update lose four times as much: at 120 Hz the drag on a straight was five
times the original's by the end of the first lap, and it grew with every lap.

A step now keeps the length of the pair. The last one applies the loss of the
original's one turn, which follows from the yaw pair.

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
| seconds to 50 | 2.10 | 2.10 | 2.10 |
| seconds to 100 | 3.47 | 3.47 | 3.47 |
| seconds to 150 | 5.50 | 5.50 | 5.50 |
| seconds to gear 2 | 3.13 | 3.13 | 3.13 |
| seconds to gear 3 | 5.03 | 5.07 | 5.07 |
| seconds to gear 4 | - | - | - |
| speed after 5 s | 140 | 140 | 140 |
| distance after 5 s | 9484 | 9449 | 9433 |

| brake | 30 Hz | 60 Hz | 120 Hz |
| --- | ---: | ---: | ---: |
| speed at the brakes | 159 | 159 | 159 |
| seconds to stop | 1.03 | 1.03 | 1.03 |
| stopping distance | 2799 | 2840 | 2858 |

| corner | 30 Hz | 60 Hz | 120 Hz |
| --- | ---: | ---: | ---: |
| speed at turn-in | 115 | 115 | 115 |
| yaw rate, degrees a second | 81.7 | 81.6 | 81.3 |
| sideways acceleration, units/update2 | 5.37 | 5.36 | 5.33 |
| speed at the end | 124 | 124 | 124 |

| wall | 30 Hz | 60 Hz | 120 Hz |
| --- | ---: | ---: | ---: |
| seconds to the wall | 0.80 | 0.80 | 0.80 |
| speed before | 134 | 134 | 134 |
| speed 10 updates later | 107 | 102 | 111 |
| velocity change at the hit | 77.5 | 75.1 | 76.6 |

The field test runs the computer cars of all six circuits for 110 seconds:

| field | 30 Hz | 60 Hz | 120 Hz |
| --- | ---: | ---: | ---: |
| cars that finished a lap | 26 of 30 | 28 of 30 | 28 of 30 |
| spins | 17 | 20 | 17 |
| mean speed | 204.9 | 202.0 | 204.5 |
| drift angle, median | 0.20 | 0.11 | 0.13 |
| drift angle, 95th percentile | 1.56 | 1.88 | 1.72 |
| cars compared, all | 24 | 24 | 24 |
| mean lap, seconds, all | 59.85 | 60.17 | 59.81 |
| median lap, seconds, all | 56.73 | 55.99 | 57.02 |
| cars compared, without a spin | 8 | 8 | 8 |
| mean lap, seconds, without a spin | 45.90 | 46.65 | 46.13 |
| median lap, seconds, without a spin | 45.38 | 47.46 | 46.04 |

Cars are compared only when they finished the lap at every rate. One race is a small
sample, because one contact changes the rest of it.

A test driver that follows a recorded human line gives a cleaner comparison. It holds
full throttle, brakes for the same corners and steers for the line. It is not part of
the repository. Time for all finished laps of one race, in seconds:

| circuit | laps | 30 Hz | 60 Hz | 120 Hz |
| --- | ---: | ---: | ---: | ---: |
| 1 | 3 | 130.2 | 129.1 | 128.8 |
| 2 | 2 | 120.0 | 120.1 | 120.0 |
| 3 | 2 | 125.5 | 125.3 | 125.3 |
| 4 | 1 | 83.2 | 83.3 | 83.2 |

Circuit 1 can differ by about half a second a lap between two such races at one rate.

The arcade countdown is not part of the physics and runs at the same speed at every
rate. In two Arcade races each on circuit 1, the clock at nine checkpoints showed from
one second less than at 30 Hz to two seconds more. Other circuits were not measured in
Arcade, because the test driver cannot pass traffic there.

`tests/test_physics_rate.cpp` drives one car on a flat plane. It holds launch, gear
shifts, coasting, falls, held corners, slides, small steering corrections, the length of
the direction pair, flights over a crest and wall hits near the 30 Hz result.

Known differences at 60 and 120 Hz:

- Full braking takes 1 to 4% more distance.
- A car that is thrown into a slide on a flat plane drifts up to 0.1 radian further.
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
