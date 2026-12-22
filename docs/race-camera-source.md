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

## Port features in this function

The [camera settings](configuration.md) scale the distance and height through
two host calls. The pit view has only ever scaled X, not Z. This replacement
keeps that. Whether the pit view should ignore the setting is a separate
question.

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
