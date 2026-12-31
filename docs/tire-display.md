# Tyre condition display

Status: **Implemented**, off by default. Checked in the running USA game on
Linux; see [Game check](#game-check) and [Limits](#limits).

## For players

The display is a small car seen from above. Each tyre has its own colour.

| Colour | Meaning |
|---|---|
| Green | New tyre. |
| Yellow | About half way to worn. |
| Red | Worn. The game asks for a pit stop at this point. |
| Dark red | Past the notice, close to the least grip a tyre can have. |

Turn it on in one of two places:

- F1 settings, **Enhancements**, **On screen**, **Tyre condition display**.
- The game's own options, **GAMEPLAY**, **TYRE DISPLAY**.

The change applies immediately. The display shows in single races and
championship races when pit stops are on, for one or two players. It hides
during a pit stop, because that screen has its own tyre gauge, and after you
finish. It is not drawn for three or four players.

This is about the original race display. With [another race display](modern-hud.md), Modern
always shows its own tyre wear and fuel. Minimal shows them while this setting is on, for one
to four players. Hidden never does.

| Layout | Place |
|---|---|
| One player | Right side, above the rev counter. |
| Two players, one above the other | Right side of each half, between rank and speed. |
| Two players, side by side | Outer edge of each half. |

## How it works

[guest/tire_display.c](../guest/tire_display.c) is a port addition, not
recovered code. `func_80050860` calls it once per frame, after the race HUD and
before the pause menu. It only reads race state. It writes display-list
commands and nothing else in guest memory.

- `lambo_get_tire_display()` at `0x8F000150` returns the setting. The vanilla
  guest build answers 0, so it never draws.
- `pit_stops_enabled` (`0x800CE7B0`) must be set. Tyres do not wear without it.
- The colour comes from `tire_grip[wheel]` (vehicle `+0xD0`) divided by the grip
  of a new tyre of the same axle, category and difficulty.
- Red is at a share of 0.84, the value at which
  [the vehicle physics](vehicle-physics-source.md) shows the worn-tyre notice.
  Yellow is half way, at 0.92. The darkest red is at `tire_floor`
  (`0x8008930C`), the grip that wear cannot go below.
- Wheels 0 and 1 are the front axle. The left or right side of each wheel is
  read from the sign of `wheel_offset_x` (`0x80089110`). The car faces its own
  +Z, and +X is its left. In the USA ROM wheels 0 and 3 are on the left.
- The video output applies gamma, so the drawn colours are darker than the ones
  on screen.
- One player and stacked two-player use the existing right-edge pin, so the
  display follows the HUD in widescreen.
- A frame whose display list is nearly full skips the display.

The setting is `tire_display` in `graphics.json`.

## Tests

[tests/test_tire_display.cpp](../tests/test_tire_display.cpp) runs the compiled
guest dispatcher and checks the rectangles, colours, places and conditions. It
needs Clang with MIPS support, but no ROM.

~~~text
ctest --test-dir build -R "lambo_(tire_display|live_config|native_options|hud_blue_bar)"
~~~

The [dispatcher parity harness](hud-dispatch-source.md#verification) keeps the
setting off, which checks that the original frame is unchanged.

## Game check

On 2026-12-24 a Linux build ran the USA ROM with RT64 on a software Vulkan
driver. Screenshots showed the display in the right place in:

- a single race at 16:9 and 4:3, and a championship race at 16:9;
- two players, one above the other and side by side, at 16:9;
- the pause menu.

A race with the steering held left wore the right tyres more than the left
ones, as it should. For the worn colours the grip values were written into
guest memory, because natural wear takes many laps. The side-by-side layout was
also chosen by writing its flag.

## Limits

- No full race was driven down to the worn-tyre notice with the display on.
- The pit view and the finish are covered by the test, not by a screenshot.
- No hardware graphics driver, Android device or 21:9 window was checked.
