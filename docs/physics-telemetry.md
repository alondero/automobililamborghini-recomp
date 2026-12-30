# Physics telemetry

The port can tell force feedback, sound and mods what the physics did to a human
car. It is a copy. Readers never see a game record and cannot change one.

The fields and units are in
[`include/lambo/telemetry.h`](../include/lambo/telemetry.h).

## Contract

- **When:** one sample for each human car in each game update, 30 a second, at
  every [physics rate](physics-rate.md). `update` goes up by one each time.
- **Who:** players 1 to 4. Computer cars are not in it. The
  port's own [effects](modern-effects.md) read them through `computer_car()`.
- **Units:** speeds are world units per update. A yaw rate is radians per update.
  `speed` is the speedometer value.
- **Slip, spin and grounded** describe the last step of the update. **Wall contact**
  is
  that of the hardest impact in any step.
- **Layout:** 32-bit words. New fields go at the end.
- The settings and the game do not depend on a reader.

## Host code

~~~cpp
#include "lambo_physics.h"
if (const auto car = lambo::physics::telemetry(1)) use(car->wheel[2].slip);
~~~

Any thread may call it. The result is empty for a bad player, outside a race, or
when the last sample is older than 150 ms, as in a paused game.

## Mods

~~~c
LamboVehicleTelemetry car;
uint32_t bytes = lambo_get_vehicle_telemetry_v1(1, &car, sizeof(car));
if (bytes == sizeof(car) && car.wall_corners != 0) { /* ... */ }
~~~

The result is the number of bytes copied. It is 0 for a bad player or address, and
outside a race. A mod built with an older, shorter struct gets the fields it knows.
Mods run on the game thread and ignore the age: compare `update` to find a new
sample.

## Not connected yet

The [race camera](race-camera-source.md#movement-with-the-car) reads it. [Slip rumble](slip-rumble.md) and
[engine audio](engine-audio.md) keep their own inputs. No wheel with force feedback
was tested.

`tests/test_physics_telemetry.cpp` checks the values, the limits, the age and that
publishing writes no guest memory. The mod export was called from that test, not
from a compiled mod.
