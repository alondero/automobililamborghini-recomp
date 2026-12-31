# Weather and time of day

Status: **Implemented**. Original is the default. Checked in the running USA game on Windows
with Direct3D 12; see [Checks](#checks) and [Limits](#limits).

## For players

Choose it in F1 settings, **Enhancements**, **Weather and time of day**. The ARCADE SETUP
screen of the game has the same setting. The change applies immediately, also in a race.

| Choice | What you get |
|---|---|
| Original | The weather of the original game. |
| Sunset | A low sun, an evening sky and warm light. |
| Night | A dark sky, and headlights on every car. |
| Wet | Rain, mist and grey clouds. Computer drivers brake earlier. |
| Wet night | Rain and headlights. |
| Changing | Starts by day, goes through a sunset and ends at night. |

- **Championship weather** gives each of the twelve rounds its own choice. Same follows the
  choice above.
- **Rain** is Modern, Retro or Off. Off keeps the race wet, without falling rain.
- **Rain amount** goes from 10% to 100%.
- **Rain on the camera** shows drops and streaks on the picture.

Changing follows the leading player: it is evening in the middle of the race. A time trial
goes from day to night in three laps.

The weather does not change the grip of your tyres. The demo keeps the original weather.

You do not need the **JP weather** mod for this. If you still have it, choose Original here
and the mod works as before. Any other choice replaces the mod's weather.

## How it works

One small state drives everything: how warm the light is, how dark, and whether it is wet.

| Part | Source |
|---|---|
| Choices, fog, light, sky and computer drivers as arithmetic | `src/lambo_weather.*` |
| The running race: fog in guest memory, progress of a changing race | `src/lambo_weather_runtime.*` |
| Which goes first, the setting or a mod | `src/lambo_mod_gameplay.cpp` |
| Evening sky from the circuit's own picture | `src/lambo_sky_art.*` |
| Rain, puddles and drops | [rain](rain.md) |
| Headlights | `src/lambo_night.*`, patch 0066 |

Fog is written after the game has loaded the race, and the circuit's own fog comes back
when the choice becomes Original. With Original, nothing is written.

`LAMBO_WEATHER_TIME`, from 0 to 1, holds a changing race at that share of its way. It is for
test runs.

## Checks

~~~text
ctest --test-dir build -R "lambo_weather|lambo_sky_art|lambo_rain"
python tools/show_feature.py scenarios/weather-matrix.json --renderer rt64
~~~

- `tests/test_weather_core.cpp`: Original changes nothing, all values stay in range, and
  rounds, modes and player counts resolve correctly.
- `tests/test_weather_runtime.cpp`: fog in guest memory, and the order of setting and mod.
- `tests/test_sky_art.cpp`: the evening sky is made again when the sun or the artwork changes.
- `tests/test_scene_spotlights.py`: runs the lamp functions of the shaders. At dusk the sun's
  ray-traced shadows go by the same share as the headlights come.
- `scenarios/dusk-shadows.json`: at the start of dusk, a car still throws its long ray-traced
  shadow.
- `scenarios/weather-matrix.json`: compares pictures on the starting grid. The evening sky
  is warmer than the day, the night is darker, the road in the headlights is brighter than
  the road at night beside them.

Pictures of all six circuits were looked at for Sunset, Night, Wet and Wet night, and of a
race with four players for Sunset and Night.

## Limits

- Long evening shadows need [ray-traced shadows](rt-shadows.md). The original shadow below a
  car keeps its size.
- With Rain off, a wet race keeps the circuit's own sky.
- Linux, Android and Vulkan are not checked.
