# Post-processing

Four optional effects on the 3D picture of a race. They are off by default and change
live. With all of them off, the renderer records the same commands as before.

| Setting | Values | Effect |
| --- | --- | --- |
| Glow, `post_bloom` | Off, Low, Medium, High | Light spreads from brake lamps, from other draws marked as lights and from very bright areas. |
| Colours, `post_tonemap` | Original, Filmic, Vibrant | Filmic is the AgX curve with its "punchy" amount of colour. Vibrant adds contrast and enriches dull colours. |
| Speed blur, `post_motion_blur` | 0 to 1 | Radial blur towards the edges. It starts at 100 km/h and is full at 320 km/h. |
| Darker corners, `post_vignette` | false, true | Vignette. |

## Where it runs

RT64 has no separate layer for the game's 2D drawing: the HUD goes into the same
picture as the world. The pass therefore runs inside the frame, after the last
perspective draw and before the first draw after it. The HUD, the pause menu, the
game's menus and the port's own interface are drawn later and never pass through it.
This holds for SDR and for [HDR output](hdr.md), which reads the finished picture.

1. The picture is copied to linear light, with one value for each pixel.
2. With glow on, the marked draws are drawn again to a mask, against the finished
   depth. A lamp behind another car adds no light.
3. For each view, the mask and the highlights go through five half-size steps down and
   up, a dual filter blur. It reads only that view, so in a split screen no light
   reaches a neighbour. Without a marked draw there is no mask.
4. One draw for each view writes the result back. Speed blur stays inside its view, and
   each view has the speed of its own car.

The code is [patch 0095](../patches/0095-rt64-scene-post-processing.patch):
`ScenePostPass` in the renderer, `rt64_scene_post.h` for the curves and four shader
files. It knows nothing about the game.

## What the port decides

[lambo_scene_effects.cpp](../src/lambo_scene_effects.cpp) fills one snapshot for each
graphics task on the game thread: whether it is a race, and the blur of each view from
the car's [telemetry](physics-telemetry.md). The renderer takes the snapshot with the
display list, so a picture and its settings cannot part. A paused car makes no new
sample, so the picture gets sharp within a few frames.

A draw is a light when its matrix group has the emissive bit, `kEmissiveGroup`.
[lambo_interpolation.cpp](../src/lambo_interpolation.cpp) sets it for brake lamps.

## Limits

- Headlights, the sun and tunnel lamps have no mark. They glow only where the picture
  is brighter than the threshold.
- HDR expansion does not use the light mask.
- There is no setting for a single circuit.
- The blur follows speed, not the movement of objects.
- The background blur of the [photo mode](ghosts-and-replay.md) is another effect, in patch 0105:
  it uses the distance from the car, and only for the photo.

## Checks

~~~text
python -m unittest tests.test_post_process_shaders
python tools/run_scene_effects_probe.py scene-post
python tools/show_feature.py scenarios/post-process-smoke.json
ctest --test-dir build -R "lambo_(scene_effects|config_live_updates|frontend_settings)" --output-on-failure
~~~

- The unit test compiles every shader for Vulkan and Direct3D 12 and runs the curves on
  the CPU from 0 to 100.
- The probe runs the production pass without a ROM. It measures the halo, the blur, the
  untouched 2D layer and the byte-identical picture with the effects off, with the
  Vulkan validation layer when that is installed.
- `scenarios/split-screen-effects.json` plays a two-player race with every effect on.
- The scenario pauses one race, changes the settings and compares the frozen pictures.

These ran on Mesa's software Vulkan driver, which has no 2x MSAA. Not measured: time on
a real graphics card, Direct3D 12, an HDR screen and Android. `post_ms` in the
[`[render-cost]` log line](ANDROID.md) gives the GPU time on any machine.
