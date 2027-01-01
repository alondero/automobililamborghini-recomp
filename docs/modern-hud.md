# Race display

Status: **Implemented**. Original is the default. Checked in the running USA game on
Windows with Direct3D 12; see [Checks](#checks) and [Limits](#limits).

## For players

Choose it in F1 settings, **Enhancements**, **On screen**, **Race display**. The change
applies immediately.

| Choice | What you see |
|---|---|
| Original | The display of the original game. |
| Modern | A sharp new display with more information. |
| Minimal | Place, lap and speed, and arrows before curves. |
| Hidden | No display. The arrow into the pit lane still shows in a race with pit stops. |

The start lights, messages, pit stop gauges and pause menu stay on with every choice. The Modern and
Ultra presets choose Modern. The Authentic preset chooses Original.

With the [rear-view mirror](rear-view-mirror.md) on, the start lights, messages and signs move
below it, and the arcade clock moves to the right.

Modern shows:

- Your place, your lap and the running order with the time between cars.
- Lap time, last lap, best lap and the record. After your first lap it also shows how far
  ahead or behind your best lap you are.
- Speed, gear, engine speed and shift lights. The dial turns red when it is time to shift.
- A map with north at the top.
- A radar when another car is close. It shows in races with one player.
- Tyre wear and fuel in races with pit stops. Minimal shows them too when the
  [tyre condition display](tire-display.md) is on.
- Pit stop prompts that show each player's own steering key or stick. In split
  screen every player sees the device and Controls profile assigned to them.

The game does not simulate tyre temperature, so the display shows wear only.

## How it works

The game draws its display on its own 320 by 240 grid. The new display is a RmlUi
document, so it is drawn at the resolution of the window.

| Part | Source |
|---|---|
| Guest side: leaves its own commands out | `guest/hud_dispatch.c`, `guest/hud_style.h` |
| Which style is active | `src/lambo_hud_style.h` |
| Copy of the race state, once per update on the game thread | `src/lambo_race_snapshot.*` |
| Times, gaps, order, radar and map arithmetic | `src/lambo_race_hud_model.*` |
| Document and shapes | `src/ui/lambo_race_hud_view.*`, `src/ui/lambo_canvas.*`, `assets/frontend/race_hud.*` |
| Presentation thread | `src/ui/lambo_race_hud.*` |

The original dispatcher always runs in full, because it also counts down messages and
handles the pause menu. For the other styles the guest then takes back the display-list
commands that it added. The attract-mode demo always keeps the original display. So do
headless runs, which have no frontend to draw another one.

The table of routes holds the routes of every circuit. The map starts at the route in the
track's start record, not at the first entry of the table.

Write colors in the stylesheet as `#rrggbbaa`. RecompFrontend reads the last value of
`rgba()` as 0 to 1, while RmlUi itself reads it as 0 to 255.
`tests/test_frontend_assets.py` checks this.

## Checks

~~~text
ctest --test-dir build -R "lambo_race_hud|lambo_hud_dispatch_parity"
python tools/show_feature.py scenarios/modern-hud.json --renderer rt64
~~~

- `tests/test_race_hud.cpp`: the snapshot and the arithmetic.
- `tests/test_race_hud_layout.cpp`: each style shows what the table says, and nothing overlaps or leaves the screen from 640x480 to
  5120x1440, for one to four players.
- `tests/test_hud_dispatch_parity.cpp`: Original is unchanged, and the other styles change
  only the display list.
- `scenarios/modern-hud.json`: takes a picture of each style on the starting grid and
  compares them.

Pictures of the running game were looked at for one to four players, the start, a race and
the pause menu.

## Limits

- The pit stop, the finish and two players side by side are checked by the layout test
  only, not in the running game.
- Linux, Android and Vulkan are not checked.
- When the style changes, one picture can show the old and the new display together, or
  neither. The settings menu covers the race at that time.
