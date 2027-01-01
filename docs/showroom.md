# Showroom

Status: **Implemented**. Off by default. The Modern and Ultra presets turn it on.

## For players

Turn it on in F1 settings, **Enhancements**, **On screen**, **Car select**: Original or Modern.

The car select screen becomes a hall with the car on a turntable.

| To do this | Default keyboard and mouse | Default controller |
| --- | --- | --- |
| Look around | IJKL, or drag with the left mouse button | Right stick or the C buttons |
| Look closer | Hold Z, or turn the mouse wheel | Hold Z (LT on Xbox, L2 on PlayStation) |
| Rev the engine | Hold E | Hold R (RT on Xbox, R2 on PlayStation) |
| Go back | C | B (Xbox B, Circle on PlayStation) |

The hints at the bottom of the screen show the buttons of the device you are
using and the bindings in **Controls**. They update after a remap or when you
pick up another device. Keyboard prompts show the key or its name; controller
prompts use that pad's pictures. An input with no binding shows **Not set**.
**Button icons**, in **General**, overrides automatic pad detection. See
[controllers and input](controllers.md#player-facing-behavior).

- The turntable waits while you look around.
- The card shows power, torque, top speed and acceleration. Each bar runs from the
  weakest to the best of the eight cars.
- The three labels name the engine, its place and the driven wheels of the real car. The
  game drives all cars the same way, so there is no bar for handling.
- Revving needs **Engine sound** set to "Detailed". The original engine sounds belong to
  a car that is on the road.
- **Car reflections** also works here.

You choose the car, its paint and the gearbox as before.

## How it works

The game keeps its own menu: the list of buttons, the cursor, what is locked and the sound.
`guest/showroom.c` draws the hall and the car in place of the menu's picture and asks the
host for the camera. With the setting off it does nothing, and the original screen is
unchanged.

| Part | Place |
| --- | --- |
| Hall, turntable and car in the picture | `guest/showroom.c` |
| Camera, engine speed, lamps and what the overlay shows | `src/lambo_showroom.*` |
| Texts and bars | `src/ui/lambo_showroom_view.*`, `assets/frontend/showroom.*` |

The engine is the [synthesizer](engine-audio.md) of the race with a load that only slows
the engine down.

## Checks

~~~text
ctest --test-dir build -R "lambo_showroom|lambo_menu_screens_parity|lambo_interpolation_tags"
python tools/show_feature.py scenarios/quick-restart-and-showroom.json --renderer rt64
~~~

`lambo_showroom_layout` lays out the texts for all eight cars from 640x480 to 5120x1440,
with keyboard, plain-name and four-glyph prompts, and loads PromptFont.
The scenario visits the showroom, revs the engine, drives off and restarts the race.
