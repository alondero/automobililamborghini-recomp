# USA vehicle movement source replacement

Status: **Implemented**. [guest/vehicle_motion.c](../guest/vehicle_motion.c)
replaces the complete function `func_800170C4`, runtime
`0x800164C4..0x8001911C`, body SHA-256
`3ed379cfa4305d818da7d908d9712e50bf4dd431f1bd436f84dda68f74cfef3e`.
The shared oracle method, game runs, limits and record layouts are in
[race core source](race-core-source.md).

## What it does

The engine update calls it for one vehicle from `0x80026B0C`, on the game
thread. The argument is an s16 vehicle index.

1. Add 3 units of gravity to the fall, limit it to 151 units, and move the car
   by its velocity.
2. Turn the body by the angle that the last update chose. A turn that would
   lay the car on its side is refused.
3. Run [wall collision](wall-collision-source.md).
4. Find the ground under each wheel and measure the gap. A fall faster than 40
   units compresses the suspension, up to 12 units.
5. Choose three support points and place the car on the plane through them.
6. Choose the turn toward the new ground normal, at most two degrees.

| Wheels down | Support |
|---|---|
| 0 | None. The car keeps falling. |
| 1 | The wheel and its two neighbours. |
| 2, same side or axle | Both, and a point midway between the other two. |
| 2, diagonal | Both, and the wheel on the side the body leans to. |
| 3 | Those three. |
| 4 | Three of them. The four heights decide which one is left out. |

The last position and surface of each player's wheels are stored for tire marks
and spray.

It can run as one of several steps in an update. A step before the last one only
moves the car along and tests the walls; see [physics rate](physics-rate.md).

## Original behavior kept on purpose

In the diagonal case the original compares two sides, but both use the same
wheel. The first side is always zero, so only the body's lean decides.

## Unreachable outcomes

The parity test names these outcomes. The source leaves out the code behind all
but the last.

| Address | Why |
|---|---|
| `0x800172FC`, `0x80017400` | A limit on the suspension stroke that the surrounding tests already ensure. |
| `0x80017F5C`, `0x80018008` | The diagonal case above. |
| `0x800170A4` | Both outcomes continue at the same place. |
| `0x80016C64` | It needs an up vector of all zeros. An earlier division would already have made that a NaN. |

With four wheels down, some choices happen only when float rounding makes the
four sums disagree. The fixtures reach them with heights near 2^20.

## Verification

~~~text
cmake --build build --target lambo_vehicle_motion_parity_tests
ctest --test-dir build -R lambo_vehicle_motion_parity --output-on-failure
python -m unittest tests.test_race_core_evidence
~~~
