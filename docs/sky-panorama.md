# Sky panorama

The USA sky emitter (`func_800102D8`, runtime entry `0x8000F6D8`) draws a flat
picture behind the world: two rows of eight tiles, 128 units a tile, at Z=-220.
It slides the picture sideways with the heading, slides it up and down with the
pitch, and rolls it with the camera. A real sky does none of that. The error is
small in the original's narrow 4:3 view and grows with a wide window, a wide field
of view and a camera that looks up.

The port draws the same artwork as a ring around the camera and turns it with the
camera's own view matrix.

## The ring

Night, rain and sunset use tiles of the port on the same ring. The sunset is made from the
circuit's own artwork by `src/lambo_sky_art.*`; see [weather](weather.md).

Eight tiles are a full turn, so the ring is 1024 units of artwork long and its
radius is `1024 / 2 pi`, about 163 units. A unit of artwork therefore covers the
same angle across and up, and the picture keeps its proportions in every direction.
Zero height is the horizon. A point at `units` along the ring and `height` above
the horizon is at

~~~text
angle = units * 2 pi / 1024
(-radius * sin(angle), height, radius * cos(angle))
~~~

in the axes of the world. Each tile has eight slices, so a slice turns 5.6 degrees.

The artwork ends 128 units above and below the horizon, 38 degrees. From there a
cap closes to a point straight up and straight down. It repeats the edge row of the
artwork, so it has colour but no clouds. Each slice of a cap gathers to its own
middle, which can show as faint streaks when the camera looks far up.

The game's projection clips beyond 550 units with one player, 450 with two and 275 with
three or four. Vertices hold eight steps to a unit and the matrix divides by eight, so
the ring sits 163 units away and its ends 213. Dividing moves no sightline.

## Drawing it

The sky is guest source, [guest/sky.c](../guest/sky.c). Its `SKY_BEGIN` request
records the list cursor after the matrices and material setup. Its `SKY_END` request
comes after the six original quads. The port then:

1. checks the task, the cursor, the matrix commands and all sixteen textures;
2. builds the slices that can be in view, in its own buffer;
3. writes the rotation of the world view matrix, without its position, over the flat
   picture's matrix and changes the command that multiplies it into one that loads
   it, because the view matrix already has the roll;
4. rewinds to the recorded cursor and calls its list instead of the six quads.

If a check fails, the original draws stay. The diagnostic renderer also keeps them.
An imported course's own sky uses the same matrix with the imported shape.

The world view matrix is ready in time: [guest/race_camera.c](../guest/race_camera.c)
writes it before the sky is drawn, and the sky and the world read the same one. The
sky can therefore not slide against the track.

A slice is left out only when no part of it can be in view. The test uses a cone
from the middle of the view to its corner. A paused game builds no new list, so the
cone covers windows up to 8:1, for a resize during a pause.

### Sun and lens flare

The game's flare guesses where the sun is from the flat picture. `guest/sun_flare.c`
asks the port with `lambo_get_sun_line` instead, and the port projects the sun of the
ring with the same view matrix. The sun is at the game's own heading for the circuit
and 43.3 units above the horizon, which is where the original puts it. When the ring
was not drawn, the original's line is used. Split screen has no flare, as in the
original, so the port answers for one player only.

## Guest bridge and lifetime

All guest fields use `MEM_W`/`MEM_H` for word-swapped memory. The bridges run on the
guest game thread while a view is drawn.

| Address | Meaning |
| --- | --- |
| 0x800A2BFC | u32 current graphics-task buffer pointer |
| 0x800A39CC | u32 display-list cursor |
| 0x800A2DBE | s16 camera whose view is drawn, 0 through 3 |
| task + 0xC0 + 64 * camera | world view matrix of that camera, s15.16 |
| 0x800A6738..0x800B6738 | matrices of the frame; the flat picture's own one is reused |
| 0x800CE6A4 / 0x800CE6A6 | neighboring s16 player count / viewport index |
| 0x800CE794 | s16 circuit index, 0 through 5 |
| 0x800A2FB8 | s16 heading of the sun in degrees |
| 0x80098238 | u32 track-data pointer; two rows of eight texture pointers at +0x254, `LamboTrackHeader::sky_textures` |
| 0x80089054 | u16 mirror masks at circuit * 4 + row * 2 |
| 0x8011F450 / 0x8011F5D0 | normal/mirrored vertex banks, two rows of twelve 16-byte vertices |

Heap storage is keyed by task pointer and viewport. A sky is two rows and two
caps of 64 slices, 256 quads, or 640 at night and in the evening, where each row has four
bands. While one sky changes into another, both are drawn. Heap memory is never given back,
so each buffer has room for two skies of 640 quads from the start: 170 KiB for each task and
viewport. A quad is 64 vertex bytes and at most nine commands. A texture is loaded only when it
differs from the last one. RT64 starts a new draw call at each texture load, and
frame interpolation pairs every call with each previous call of equal hash; see
[Performance](performance.md#sky-panorama-texture-loads-2026-12-17). Three
replacement commands occupy the game's roughly 31 KiB task arena.

The call uses F3D `G_DL` (0x06) between RT64's extended-address enable and disable.
That keeps bit 31 of the pointer. `gEXDisplayList` stores only 28 address bits, so
RT64 would read the pointer as segmented memory.

The frame builder at 0x80000FDC..0x80001028 selects task pointers 0x800BF240 and
0x800C6C90 (slot + 0x68, stride 0x7A50). Lists start at task + 0x1C0 and end
before scheduler fields at task + 0x79C0.

Storage lives for the game's RDRAM/heap lifetime. The runtime graphics action
in `ultramodern/src/events.cpp` calls `send_dl` before arming DP completion.
The scheduler waits for completion before reusing graphics tasks, and
`RT64Context::send_dl` interprets guest lists before returning. The list therefore
lives as long as the original task's vertices.

### Race-start asset lifetime

The actual menu-to-race transition exposed a separate lifetime bug. A final
menu task still referenced `0x801F8B40` when the state-7 loader overwrote that
asset with race textures. A hardware watchpoint caught the write in
`osPiStartDma_recomp`, called by `boot_pad_apply_calibration`. RT64 subsequently
interpreted `0xFFFEFFFE` texture pixels as color-image commands. The resulting
invalid framebuffer readback zeroed the extended sky heap, so the eventual
display-list crash misleadingly appeared to originate in the sky sublist.

Delaying SP completion until after parsing did not fix this: the main game loop
can dispatch while one previous graphics task remains outstanding, including a
task still queued in the guest scheduler. That experiment was reverted.
The host call at the start of the [state dispatcher](game-states-source.md) now skips the
update when state (`s16` at `0x800CE6AC`) is 7 and the `s16` outstanding-task counter at `0x80098270` is
positive. The main loop continues receiving completion messages and retries
loading on a later dispatch. The check runs after a developer warp.

Counter evidence: submission increments at `0x8000574C`; the main loop consumes
task-done messages and decrements at `0x800014B4`. The current unsubmitted frame
is not counted. Waiting natively on this counter would deadlock its owner;
deferring dispatch preserves message processing and drains both guest-queued
and renderer-active tasks before menu assets are reused.

## Verification

Host tests:

- `lambo_sky_projection` follows compass landmarks through the game's own heading
  conversion, checks that the artwork keeps its proportions, and compares the ring's
  projection with the world's.
- `lambo_sky_panorama` builds real lists in synthetic guest memory and casts rays
  through many cameras, fields of view, window shapes and view layouts. Every ray must meet
  the ring once, at the artwork that belongs to that direction. It also checks
  storage, list termination, culling, the sun line, the imported sky and that a bad
  cursor, matrix or texture leaves the original draws.

~~~text
ctest --test-dir build -R "lambo_(sky|camera_projection)" --output-on-failure
python tools/show_feature.py scenarios/sky-turning-smoke.json
~~~

A scenario can turn the camera for a capture: set `LAMBO_CAMERA_ORBIT` or
`LAMBO_CAMERA_VIEW` in its `developer_env`.

Runs of the built game on Linux with Mesa's software Vulkan driver, looked at frame by
frame on 2026-12-25:

- `sky-turning-smoke` passes all 600 frames.
- Circuit 1 with the camera turned to 60, 270, 300 and 330 degrees and tilted to -15 and
  -25, next to the build before the ring. The old sky stretched sideways and ignored the
  tilt. The ring keeps its proportions and its horizon, and the flare sits on the sun.
- Circuits 2, 4, 5 and 6 with the camera turned to 60 degrees. On circuit 3 a bridge hid
  the sky.
- Two and four players on circuit 1. Four players need the short far plane: an earlier
  ring at 326 units was clipped away there, and the host tests now check the distance.

Not run: Direct3D 12, Metal, a physical GPU, and the ring in rain or at night.
