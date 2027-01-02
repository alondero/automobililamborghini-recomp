# Presets and performance

## Graphics preset

Graphics preset changes many settings at once. The game first lists every change. Apply
saves them; Cancel or Discard leaves everything as it was. A preset is not a mode: it
writes normal settings, and you can change each of them later.

| Setting | Authentic 1997 | Low hardware | Modern 2026 | Ultra |
| --- | --- | --- | --- | --- |
| Aspect ratio, HUD position | Original | kept | Expand, 16:9 | Expand, 16:9 |
| Resolution | Original | 2x original | Auto | Auto |
| Supersampling | Off | Off | Off | Off |
| Anti-aliasing | None | None | 2x | 4x |
| Frame rate | Original | Original | Display | Display |
| High-precision colour | Off | Off | Auto | Auto |
| Dynamic resolution | Off | kept | kept | kept |
| Car reflections | Off | Off | Modern | Modern |
| Glow | Off | Off | Medium | High |
| Colours | Original | Original | Filmic | Filmic |
| Speed blur, darker corners | Off | Off | Off | 50%, On |
| HDR output | Off | Off | Off | On |
| Track detail, draw distance | Original | Original | Enhanced, Far | Enhanced, Far |
| Smoke, sparks and flames | Original | Original | Modern | Modern |
| Fog and sky in 3-4 player races | Original | Original | Clearer, with sky | Clearer, with sky |
| Camera distance, height, field of view | 100%, 100%, 0 | kept | 40%, 70%, 25 | 40%, 70%, 25 |
| Speed view, car's weight, camera shake | Off | kept | 12, On, 50% | 12, On, 50% |
| Hood and bumper views, fog | Original | kept | kept | kept |
| Rear-view mirror | Off | kept | kept | kept |
| Race display | Original | kept | Modern | Modern |
| Car details on car select | Off | kept | On | On |
| Tyre display, blue HUD bar | Original | kept | kept | kept |
| Engine sound (after a restart) | Original | kept | Detailed | Detailed |
| Tyres and wind, tunnel echo, exhaust pops | Off | kept | On | On |
| Car select | Original | kept | Modern | Modern |
| Ghost car | Off | kept | Best lap | Best lap |
| Replay and photo mode | Off | kept | On | On |
| Quick restart | Off | kept | On | On |
| Ray-traced shadows | Off | Off | Off | On with DirectX 12 and ray tracing |

Every preset keeps races, physics, driving, controllers, window size and texture packs.
A graphics card without 4x or 2x anti-aliasing gets the next lower level. HDR output
stays normal on a screen without HDR.

The table is in [lambo_graphics_presets.cpp](../src/ui/lambo_graphics_presets.cpp). The
review text comes from the same rows. Each preset has a scenario, such as
`scenarios/preset-modern.json`, with its exact values. The settings test compares them.

## Performance display

`performance_overlay` is `Off`, `FPS only` or `Detailed`. It sits at the bottom, between
the map and the speedometer, and hides while a menu of the port is open.

- FPS: pictures shown each second.
- Game: updates of the game each second. The game aims for 30.
- CPU and GPU: time for one picture. CPU is the render thread's own work only.
- The internal resolution, its scale and the graphics system.

The numbers cover half a second and come from RT64
([patch 0097](../patches/README.md)).

## Dynamic resolution

`dynamic_resolution` is off by default. When it is on:

- It compares the GPU time of a picture with the time between two pictures at the chosen
  frame rate. The slowest rate that it aims for is 30.
- Over 85 percent for ten game updates lowers the resolution. One slow picture does not.
- Under 65 percent for sixty game updates raises it by one step, if that will still fit.
- Scales are whole numbers, so the HUD stays even. Your Resolution is the highest one,
  and twice the original is the lowest one.

It cannot help when the CPU is the slow part.

## Checks

~~~text
ctest --test-dir build -R "lambo_(presets_and_drs|frontend_settings)" --output-on-failure
python tools/show_feature.py scenarios/preset-modern.json
~~~
