# Car reflections

`car_reflections` (Graphics, Quality) makes paint, windows and wheels reflect the sky
and the sun. It is `Off`, `Subtle` or `Modern`, changes live and needs no ray tracing.
Off is the default and records the same commands as before.

## What reflects

[lambo_interpolation.cpp](../src/lambo_interpolation.cpp) marks the matrix groups of a
car and of the object at its place with `kCarGroup`. `classify()` in
[lambo_car_paint.cpp](../src/lambo_car_paint.cpp) then names each draw:

| Class | Draw | Light |
| --- | --- | --- |
| `CarBodyPaint` | Lit, first matrix of the group | Clear coat, 4 percent head-on |
| `CarChromeWheel` | Lit, one of the next four matrices | Metal in the middle; the tire stays dull |
| `CarGlass` | The car's blended window layer | 6 percent, over a dark tint |
| `None` | Everything else: shadow, brake lamp, track, sky, HUD | None |

The table comes from the draws that RT64 reported in a race on Circuit 1. A body is 4 to
62 triangles for each draw and a wheel is 28. Wheels turn around Z in their own space.

## What they mirror

The game thread builds a small picture of everything around the car, 256 by 128, from
the art of the circuit's own sky, the night sky or the rain clouds. It is made again only
when the sky changes. Below the horizon it is a dull road colour. An imported course
gets a plain gradient. The sun stands where the sky shows it. At night and in rain it
gives no highlight. In a tunnel both lights fade with the game's own tunnel flag.

## Drawing it

[Patch 0096](../patches/0096-rt64-surface-reflections.patch) adds
`SurfaceReflectionPass`. Right after the last car draw of a view it draws the same
triangles again, against the depth that is there, and blends the light over the native
picture. Smoke, rain and the HUD are drawn later and cover it. It writes no depth and no
coverage. A surface without vertex normals uses its flat faces. Fog fades the light like
the car itself. `post_ms` in the [render cost log](ANDROID.md) includes the pass.

A coarse model shows whole panels edge-on, where a real clear coat becomes a mirror. That
mirror showed the dark road and drew a black border around the car. So the angle stops at
a third of a full mirror, and paint gives up only as much as the mirrored light replaces:
a reflection never makes paint darker.

`rt64_surface_reflection.h` has the light model: Schlick's Fresnel term and a GGX
highlight.

## Limits

- Cars mirror the sky and the sun, not the track, other cars or lamps.
- The paint colour does not tint the reflection.
- The car on the original menu screens has no reflections. In the [showroom](showroom.md)
  it mirrors the hall's light boxes.

## Checks

~~~text
python tools/run_scene_effects_probe.py surface-reflection
python tools/show_feature.py scenarios/car-paint-reflections.json
python -m unittest tests.test_post_process_shaders
ctest --test-dir build -R "lambo_(car_material_class|scene_effects|brake_lamp)" --output-on-failure
~~~

The probe draws a sphere with the real pass and compares every pixel with the answer
from geometry: grazing angles are brighter, the highlight is where the normal halves the
angle between viewer and sun, and nothing outside the surface changes. The scenario turns
the camera around a car on the grid with reflections off and on.
