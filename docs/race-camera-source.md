# USA race camera source replacement

Status: **Implemented**. [guest/race_camera.c](../guest/race_camera.c) replaces
the complete function `func_80032450`, runtime `0x80031850..0x80035C54`, body
SHA-256 `1be71280e2f9a7d5ea8c3de8ec3fa55bef9913a1ec84ea2915d1c31ffbc85fd7`.
The shared oracle method, host seams, game runs, limits and record layouts are in
[race core source](race-core-source.md).

## What it does

The race frame calls it on the game thread for each viewport, from
`0x80004AF8` and `0x80005250`. The current viewport, channel and vehicle come
from globals. One call moves one camera and writes its view matrix into the
graphics task being built.

| Camera | Used when | Behavior |
|---|---|---|
| Intro | race phase is 0 | Flies to the car, circles it three degrees at a time, then starts the countdown. |
| Pit view | the racer's pit view flag is set | Looks at the car's pit box from a fixed height of 300. |
| Chase | the distance is 101 or more | Follows the car's direction of travel, at most four degrees behind. |
| Cockpit | the distance is below 101 | Fixed to the car, 80 up and 50 forward, and leans with it. |

The attract race cuts between 20 shots in a table at `0x80089740`. Each shot sets
the heading, distance, height and look offset. A shot uses the chase or cockpit
camera by its distance.

The chase distance moves toward the chosen view's setting by 80 units an update.
It does not move while a pause menu is open or after the racer finishes. Walls
push the chase camera to keep 190 units clear on each side, and the pit view 200.

Every camera also publishes its direction, sky pitch, sky roll and bearing for
the sky and minimap.

## Original behavior kept on purpose

- In the pit view, the up vector's Y is the drop from the eye to the target. The
  chase camera uses the cosine of the lean there.
- The intro and pit views write their target at different scales. The intro
  target is in world units. The others are divided by 100.
- Looking back uses the authored distance. The port's distance setting does not
  apply.

## Player camera

Status: **Experimental**. Host tests, guest tests and captures in both renderers
cover it. Play with a physical controller is **Unverified**.

The right stick turns the chase and cockpit cameras. Select steps through the
views. The host owns both, in
[src/lambo_camera_control.cpp](../src/lambo_camera_control.cpp):

- The main thread publishes each player's stick and view presses.
- `lambo_camera_control_tick` turns the stick into angles once a game update, on
  the game thread. An update is 1/30 s at every [physics rate](physics-rate.md).
- The guest asks for the results and writes the camera itself.
- `route_event` asks the camera about Select before the menu toggle, which Select
  is also bound to.

A change of view by the game's own buttons shows as a view that differs from the
host's last answer. It brings the camera back behind the car, like Select. The
pit view has its own camera: the stick does nothing there, and the race view
starts afresh after it. A press while paused is dropped.

| Guest call | Used for |
|---|---|
| `lambo_race_camera_view(channel, view)` | The new `camera_view`, before the distance is looked up. Not asked while paused, in the demo or after the finish. |
| `lambo_race_camera_orbit(channel, part)` | One part of the movement: yaw, pitch and lean in degrees, zoom as a fraction, sway and shake in world units, and the [mount](#hood-and-bumper-views). [camera_orbit.h](../guest/camera_orbit.h) lists them. |

Yaw adds to `camera_heading`. Pitch tilts the chase camera about the point it
looks at. The wall and ground limits then apply as before. In the cockpit both
turn the target about the driver; looking up stops at 4 degrees, where the sky
artwork ends. With every part 0 the arithmetic is the
original's, bit for bit; the parity test checks that.

Looking back and pause menu 2 ignore the movement. Pause menu 2 reads the camera's
position back into the heading, so the movement would add up.

| View | Row | Distance | Height |
|---|---|---:|---:|
| In car | 0 | 100 | fixed to the car |
| Close | 1 | 900 | 200 |
| Far | 2 | 1200 | 250 |
| High | 3 | 1000 | 300 |
| Wide | 2, with 0.6 zoom | 1920 | 340 |

These are the one-player values of the tables at `0x8013E610` and `0x8013E640`.
The game has the first four and picks them with the D-pad. Wide is the port's. With three or four
players the cycle is in car, far, wide, because the game has no others there.

Movement stays under 20 degrees an update. The renderer takes more for a
[camera cut](interpolation.md).

`LAMBO_CAMERA_ORBIT=yaw:pitch` and `LAMBO_CAMERA_VIEW=0..6` fix the angles and the
view for a capture.

### Movement with the car

Status: **Experimental**. The settings `camera_dynamic_fov`, `camera_chase_dynamics` and
`camera_shake_strength` are off by default. Off, every part is exactly 0.

[src/lambo_camera_dynamics.cpp](../src/lambo_camera_dynamics.cpp) is the arithmetic.
It takes one [telemetry](physics-telemetry.md) sample a game update and gives:

| Part | Follows | Limit |
|---|---|---|
| Field of view | Speed, from 80 to 320 km/h | the setting, at most 20 degrees |
| Distance | Forward acceleration | -8% to +14% |
| Sway | Sideways slip | 70 world units |
| Lean | Turning at speed | 2.5 degrees |
| Shake | Wall contact, landings, gear changes and ground off the road | 14 world units |

Distance, sway, lean and view are critically damped springs solved exactly, so they
cannot overshoot. A knock is over after 14 updates, less than half a second.

- The distance, sway and shake are added before the wall and ground limits, which
  therefore still hold.
- The field of view goes through `lambo_flow_view_fov`. The host widens the scenery's
  forward cone and the sky by the same angle, for each view by itself. With three or
  four players all views share one projection, so there the setting does nothing.
- A pause holds the movement. The pit view, looking back, the intro, the results and
  the demo have none.

### Hood and bumper views

`camera_extra_views` adds two places to the in-car view's row. The part
`CAMERA_MOUNT` says which: the driver, the hood or the bumper. The guest owns the
positions, in `place_mount()`. The own car is drawn from the hood and hidden from the
other two. Looking back always uses the driver's place.

`LAMBO_CAM_TRACE=1` logs the movement twice a second, and the angle of the cone.

## Port features in this function

The [camera settings](configuration.md) scale the distance and height through
two host calls. The pit view has only ever scaled X, not Z. This replacement
keeps that. Whether the pit view should ignore the setting is a separate
question.

The [replay and photo mode](ghosts-and-replay.md) place the camera themselves, in
`run_watch_camera()`. A [mirrored race](race-modes.md) changes only the picture. At a higher
[game rate](native-tick-rate.md) the camera moves once for each picture, by its part of an
update.

| Former hook | Now |
|---|---|
| `0x80031E80`, `0x800320E4`, `0x80032124`, `0x800321F8` | intro distance |
| `0x80032708` | pit view distance, X only |
| `0x80033E5C`, `0x80033ED8` | chase distance, X and Z |
| `0x80034A08` | chase height |
| `0x80035C40` | `CAMERA_DONE` |

## Verification

~~~text
cmake --build build --target lambo_race_camera_parity_tests
ctest --test-dir build -R lambo_race_camera_parity --output-on-failure
python -m unittest tests.test_race_core_evidence
~~~
