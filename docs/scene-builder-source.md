# USA scene builder source replacement

Status: **Implemented** USA guest C with 4,804 deterministic ROM-oracle
builds. This replaces the complete race scene builder declared as
`func_8000A6C0`. It is behavioral source, not a byte-matched build of the
original source, and it is not a renderer change: the body still writes the
same F3DEX display-list commands, matrices and light slots into guest RAM.

## Boundary and evidence

[guest/scene_builder.c](../guest/scene_builder.c) reconstructs
`func_8000A6C0`, runtime `0x80009AC0..0x8000E468`, ROM `0xA6C0..0xF068`
(4,714 instructions, `0x49A8` bytes). The body SHA-256 is
`bd94f73e351b3bf85ed892058764d1bd137e0875c2936c2f402c73383373c511` on the USA
ROM with SHA-256
`CAB2467684A58BC19C787423D704A961AA497629763367D9FE691172DE58591C`.

The body starts with one `0x1B0`-byte frame and ends at one matching epilogue
at `0x8000E460`. Its only argument is the first object index, a signed
halfword kept at `sp+0x1B2`. A static scan of symbol-covered ROM code finds:

- Eight incoming direct calls, all at the entry: `0x80004F30`, `0x800050E4`,
  `0x80005394`, `0x800053A8`, `0x800394D0`, `0x800394DC`, `0x8003C010` and
  `0x8003C01C`.
- 182 static branch edges, every one inside the declared range. No branch
  enters the body from outside it.
- No interior prologues, tail-call-shaped edges, jump tables, stored entry
  pointers or materialized entry pointers. Indirect callers are not
  established by that scan.
- Eighteen outgoing direct calls to four existing functions:
  `func_80075720` (square root, four calls), `func_80075278` (translation
  matrix, five), `func_80076024` (axis rotation matrix, six) and
  `func_80045BDC` (three).

`func_80032450` is a separate unit. It has its own `0x40`-byte frame at
`0x80031850`, its own callers (`0x80004AF8`, `0x80005250`), and no branch or
call shared with the scene builder. The older split fragment `func_8000E468`
is absorbed by the generator's split-merge record rather than registered as a
function. The replacement keeps the original entry for indirect callers and
runtime mod hooks.
[tests/test_scene_builder_evidence.py](../tests/test_scene_builder_evidence.py)
checks the ROM hash, body bytes, frame evidence, caller and callee inventory,
the separation of `func_80032450`, and the replacement wiring.

M2C assisted control-flow recovery. The original code is unoptimized, so its
statement order, repeated loads and scratch globals survive in the source. The
independent ROM oracle is the behavioral check.

## Guest data contract

[guest/scene_builder.h](../guest/scene_builder.h) declares the layouts and
address bindings that only this source uses. The track records are in
[guest/race_world.h](../guest/race_world.h). Everything compiles for the big-endian MIPS guest and is
never cast over host RDRAM. A field named `field_XX` or `unknown_XX` has a
recovered offset and width only; `D_` bindings are globals whose role is not
established.

The body runs synchronously on the game thread, once per viewport per frame.
It walks one linked list of scene objects and appends to the display list
through the cursor at `0x800A39CC`, which it owns for the duration of the call
together with the matrix counter at `0x800986B8` and the light-slot counter.

| Record | Address and stride | Recovered fields |
| --- | --- | --- |
| Scene object | `0x80910000`, `0x10C` | flags u16 `+0`, first draw node s16 `+2`, next s16 `+6`, model u32 `+8`, channel s16 `+0xE`, matrix flags s16 `+0x10`, position f32 `+0x14/+0x18/+0x1C`, six f32 at `+0x38..+0x4C`, angles s16 `+0x50/+0x52/+0x54`, matrix slot s16 `+0x56`, parent s16 `+0x58`, speed s32 `+0x90`, light set s16 `+0xB6`, light slot s16 `+0xB8`, light scale f32 `+0xBC`, tile window s16 `+0xC0..+0xC6` |
| Draw node | `0x80918000`, `0x40` | owner s16 `+0`, next s16 `+2`, model u32 `+8`, flags u16 `+0xC`, angles s16 `+0x14/+0x16/+0x18`, offset s16 `+0x1A/+0x1C/+0x1E`, colour bytes `+0x20..+0x23` |
| Track segment | pointer in the root object's model field, `0x40` | road, wall and scenery display lists u32 `+4/+8/+0xC`, origin s16 `+0x10/+0x12`, six ground materials s16 `+0x14`, sixteen point indices s16 `+0x20` |
| Track point | pointer at `0x800BF1C0`, `0x10` | x s16 `+0`, z s16 `+4` |
| Distance model | object or node model field | eight u16 thresholds `+0`, eight display lists u32 `+0x10` |
| Light set | `0x800A2FC0`, `0x28` | one F3DEX `Lights2` block per slot |
| Matrix | `0x800A6738`, `0x40` | fixed-point 4x4, integer halves then fractions |

Object flags select the path: `0x1`/`0x2` drawable, `0x4` and `0x40` reuse the
parent's matrices, `0x8` distance-selected model, `0x20` and `0x10` texture and
tile setup, `0x200` the track root, `0x400` always in range, `0x800` the
three-state animated model. Node flags `0x8`, `0x10` and `0x20` add a
translation and rotations, `0x4` a distance-selected model, `0x2` a pop, and
`0x40` suppresses the node's model.

The port's expanded race layouts are used directly. The relocations the body
needs are: objects `0x800B69A8 -> 0x80910000`, draw nodes
`0x800B8910 -> 0x80918000`, car vertices `0x800B9878 -> 0x80920000`, the
viewport-to-body map `0x800CE818 -> 0x80901100`, racer records
`0x800A5EE8 -> 0x80902000`, and the per-viewport camera tables
`0x800A2D28 -> 0x80900100`, `0x800A2DD0/DF8/E20 -> 0x80900600/700/800` and
`0x800A2EC0/EE8 -> 0x80900C00/D00`. Differences use the original record
strides. The radius table (`f32[6][5]` at `0x80088FD0`), the cone cosines at
`0x8008D8C0/C8`, the detail-bias table and the other float and double
constants keep their USA ROM addresses.

### Track visibility

For the track root the body draws the camera's own segment, then walks that
segment's authored visibility row: ten signed halfwords in 20-byte rows behind
the pointer at `0x800CE678`. Negative entries are holes. They are skipped, not
treated as a terminator, and the walk always runs all ten slots. Each remaining
entry is drawn when the mean of its sixteen points is inside the radius and
view cone, or any single point is, or its points lie on both sides of the view
axis. Drawn segment indices are appended to the list at `0x800B6758` (count at
`0x800B6742`), ending with `-1`. That list has 21 slots; the stock walk writes
at most 12.

## Rear-view mirror

The port can call the body once more in a frame, as view 0, for its
[rear-view mirror](rear-view-mirror.md). For that view only, objects that are drawn
without a test, other than the track, are tested for direction. The "drawn" mark of the
last update is ignored, the four-player radius applies, and the walks stop when the frame
has little room left. `is_mirror_view()` is false for views 1 to 4 and in the menus.

## Host seams

The twenty generated hooks and 88 relocation instruction hooks that used to
sit inside the body are removed from the generation inputs. The guest source
performs the relocated accesses directly and calls fifteen named host
functions at the retired hook positions. Each wrapper in
[src/lambo_scene_seams.cpp](../src/lambo_scene_seams.cpp) forwards to the
native that the old hook called, so enhancement behavior is re-seated, not
changed. Arguments follow o32. Results are
sign-extended words, or a float or double in `f0`.

| Guest call | Manual address | Position | Native and effect |
| --- | --- | --- | --- |
| `lambo_scene_begin()` / `lambo_scene_end()` | `0x8F000018` / `0x8F00001C` | entry and exit | Diagnostic display-list span for the renderer probes, keyed by `0x80009AC0` |
| `lambo_scene_object_begin(object)` / `lambo_scene_object_end()` | `0x8F000020` / `0x8F000024` | around each list object, the end before the next link is read | [Interpolation](interpolation.md) tags |
| `lambo_scene_lamp_begin(object)` | `0x8F000160` | before a car's fifth part, its brake lamp; a second `lambo_scene_object_end()` follows the last part | A matrix group for the lamp, so that the car's own [group](interpolation.md#brake-lamp) keeps its size |
| `lambo_scene_object_distance(distance)` | `0x8F000028` | after the 3P/4P scaling, before any reader | Returns the distance, or zero with no-LOD on so cars keep their nearest model |
| `lambo_scene_radius(authored, circuit, players)` | `0x8F00013C` | track root, once before the row walk | Returns the ROM's radius for the circuit and player count, scaled by the draw distance with no-LOD on. World units |
| `lambo_scene_cone(authored)` | `0x8F000130` | the same place, once for each of the two cone tests | Returns the cosine that fits the current field of view. `f64` in and out |
| `lambo_scene_road(segment)` | `0x8F000030` | after each road list, before the walls | [Rain](rain.md) road layer and imported-track actors |
| `lambo_scene_scenery(authored)` | `0x8F000034` | per segment with a scenery list | Returns `authored` (`players < 2`), or true with no-LOD on |
| `lambo_scene_row_entry(authored, slot)` | `0x8F000038` | each visibility-row read | Returns the authored entry, or the widened row's entry |
| `lambo_scene_row_more(authored, next)` | `0x8F00003C` | loop test | Returns `authored` (`next < 10`), or continues to the widened row's end |
| `lambo_scene_row_residual(segment, axis)` | `0x8F000040` | each segment-origin read in the visibility tests | Zero for stock tracks; the imported-course origin residual otherwise |
| `lambo_scene_near_row()` | `0x8F000044` | only when the authored tests reject a segment | Zero for stock tracks; keeps rows next to the camera on imported courses |
| `lambo_scene_drawn_slot(count)` | `0x8F000048` | each drawn-list append in the row walk and the terminator | Returns the count, clamped to slot 20 with no-LOD on |
| `lambo_scene_spray(body)` | `0x8F00004C` | after a node's distance-selected model when the object has flag `0x4` | [Rain](rain.md) wheel spray |

The first append of the camera's own segment is not routed through
`lambo_scene_drawn_slot`; it was not hooked before and always uses slot zero.

Several natives still take the guest RAM base, as they did as hooks: the
interpolation, rain and probe natives append to the display list, and the
no-LOD natives read the visibility rows. Two seams changed shape. The old hook
zeroed the halfword at `0x80098720` in place, and the guest now stores the value
that `lambo_scene_object_distance` returns. The old hook also rewrote the radius
table and both cone constants in guest RAM on every walk. The guest now asks for
the three values, keeps them for that walk, and leaves the table and constants as
the ROM has them.

The host scales its own copy of the authored table and does not trust the value it
is given. Save states of older versions can hold a rewritten table.

With every enhancement off, each seam returns its authored argument or does
nothing, and the body is retail behavior. No file parsing, renderer policy or
mutable host gameplay state is owned by this function.

## Verification

[The oracle builder](../tests/build_scene_reference.py) checks the ROM and
body digests, rebuilds the complete original body independently with only the
race-table relocations, and adds frozen test hooks at the twenty retired hook
addresses. It does not read the production hook or patch lists.

[The parity harness](../tests/test_scene_builder_parity.cpp) runs the compiled
guest replacement and that oracle on identical guest RAM over 1,920 fixtures
and 4,804 builds, about 1.65 million display-list commands. It compares:

- All persistent RAM. This includes every display-list word, matrix, light
  slot, drawn-segment list and scratch global, so the display-list stream is
  compared exactly rather than decoded. Only compiler-owned stack scratch at
  `0x7FE000..0x7FF020` is excluded.
- The ordered service and seam calls with their arguments, including the
  stack arguments of `func_80045BDC` and `func_80076024`.

Coverage is all six circuits (with their real segment counts), one to four
viewports built in sequence on the same RAM, six-car and sixteen-car fields,
cameras facing with and against the segment order, cameras turned sideways, a
zero view vector, a body one unit from the cull origin, far and near objects,
authored rows with negative holes, and every object and node flag combination
the body tests. Each case runs under five seam settings: stock, no-LOD on
(widened rows longer than the drawn list, clamped slots, scenery forced,
nearest car models, changed radii and cones), imported-course residuals and
near rows, weather and interpolation producers appending to the display list,
and all of them together. An empty list and a snapshot replay (restore RAM
after one build, rebuild, compare) are also checked. The harness fails if any
service or seam is never reached.

Measured with `gcov` on the oracle, the fixtures execute every line of the
original body except two groups that cannot run:

- Five statically dead paths: a hidden test inside a block already guarded by
  it (`0x8000BE20`), the fall-through exits of both eight-step ladders
  (`0x8000C1D8`, `0x8000E288`), an unreachable branch after the three-state
  model chain (`0x8000C480`), and node-rotation arms that repeat a test the
  enclosing block already passed (`0x8000DBEC`, `0x8000DC5C..0x8000DD3C`).
- The upper-range arms of six float-to-unsigned conversions for light bytes
  (`0x8000A21C` and five siblings). They depend on floating-point status
  flags the recompiler runtime does not model, so the recompiled original
  never took them either. The guest source implements the hardware meaning
  (values from 2^31 use the upper half-range; unrepresentable values give all
  ones); light bytes scaled by a factor near one do not reach it.

Limits of this evidence: the service calls and seam natives are deterministic
test stubs, so downstream matrix math, rain, interpolation and renderer
behavior are outside this fixture. A camera exactly on an object's cull origin
divides zero by zero; the recompiler's generated compares assert on that
input, so it is not a fixture. Fixtures are synthetic guest RAM, not captured
race frames.

### In-game comparison

Reported separately from the oracle because it is lossy and local. On
2026-12-21 a build of the previous hooked body and a build of this source,
from the same tree on Windows with MinGW GCC 15.2, each ran nineteen headless
developer-warp cases: all six circuits in one-player time trial with no-LOD
on and off, two-, three- and four-player races, and six-car and sixteen-car
races. Frames were captured every 150 display lists by the port's headless
display-list rasteriser (`LAMBO_DL_RENDER_OUT`, 320x240, not RT64). Of 165
same-frame captures compared, 164 were byte-identical. The one difference, a
late frame of the sixteen-car race, also differed between two runs of the
same build. The checked-in `harness-smoke` and circuit 1 and circuit 4
full-lap replay scenarios passed on the new build.

Not run: an RT64 presented-frame comparison, wet weather (rain needs RT64),
imported courses, reverse-direction races, Android, and Linux. The
`LAMBO_RACE_DL_DUMP_AT` display-list dump was not usable for an exact in-game
stream comparison; its walker stalls the headless run.

Run the focused tests with:

~~~text
cmake --build build --target lambo_scene_builder_parity_tests lambo_scene_seams_tests
ctest --test-dir build -R "lambo_scene_(builder_parity|seams_abi)" --output-on-failure
~~~

`lambo_scene_seams_abi` checks that each wrapper forwards its o32 arguments in
order and sign-extends its result. Parser tests cover the source and generator
wiring without a ROM. The original entry stays in the base function table
through [src/register_overlays.cpp](../src/register_overlays.cpp), so runtime
mods can find it. The guest-source smoke package requires a completed
entry/return hook pair on `func_8000A6C0` during the active-race check and
builds an ordinary-replacement conflict package for it; both passed in the
isolated game process on 2026-12-21 (see the
[fixture notes](../tests/mods/guest_source/README.md)). A Japanese body is not
installed or claimed by this USA change, and the Miyoo Mini build keeps the
retail body.
