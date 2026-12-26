# World Driver Championship tracks

Prepare 58 layout and direction variants across ten locations for Time Trials
and Single Race. This feature is experimental.

## Set up and play

1. On desktop, press **F1**, **Escape**, or your controller’s menu button to
   open Settings. In the **Mods** list, select **World Driver Championship tracks**,
   then select **Manage** in its details panel. On Android, tap
   **World Driver Championship tracks** in the launcher.
2. Select **Choose ROM** and choose your own unmodified North American
   *World Driver Championship* dump in big-endian `.z64` format.
3. When preparation finishes, the courses are enabled for the next start.
   If the game is already running, close and reopen it. From the launcher,
   select **Start Engine** on desktop or **Play** on Android.
4. In Time Trials or Single Race, use the circuit arrows to browse past the
   stock circuits. Hawaii A follows Circuit 6. With three or four players,
   Hawaii A follows Circuit 3. Moving left from Circuit 1 selects Black Forest BR.

**These races share Circuit 1’s record slot.** Use a separate profile on
desktop if you want to keep your Circuit 1 records. Arcade and Championship
use the stock circuits.

The built-in importer reads each layout’s road, trackside scenery, textures,
sky and starting grid from your WDC cartridge. Moving scenery such as the
Hawaii hang gliders, Les Gets gondolas and Black Forest airship follows its
original animation. The start lights follow the race countdown, and trackside
detail models keep their original fixed positions and orientations. The importer
samples the banked road surface from the original collision mesh and
generates AI waypoints and a minimap for Lamborghini. Your car is lit by the
road beneath it, so it is bright in sunshine and darker in shade. The turn
arrow warns of each bend on the imported road: green for gentle, yellow for
medium and red for sharp.
If you imported the courses with an earlier version, choose the ROM again to
prepare the new data.

If setup rejects your ROM, check its region and byte order and choose the file
again. Closing the picker cancels setup. During preparation, select **Cancel**
on desktop or **Cancel course preparation** on Android. A failed or cancelled
import leaves your current setup in place.

## Scenery brightness

If the scenery looks too dark or too washed out, open **Settings >
Enhancements** and change **World Driver Championship brightness**. 0% looks
like the original game. 100% looks like the original game with its **gamma
correct** option on. Your cars and the HUD stay the same.

## Track proportions

The importer converts one WDC metre to 100 Lamborghini centimetres. Road
width and banking vary along the course. In Black Forest A, the original
finish gate and the imported collision both measure 20.07 m across, with
0.39 m of banking. Hawaii A measures 4.96 km around the lap. At its fourth
checkpoint, on a bend, the original road spans 21.40 m and rises 1.10 m
across its width. The imported road spans 21.31 m and rises 1.12 m there.

The visible road comes from the WDC scene mesh. For driving, Lamborghini
uses 452 cross-sections sampled from the WDC road surface, its own cars
and handling, and its own race rules.

## Layout variants

WDC stores one city as compressed sections. For each layout, the city header
has a collision-section index list and a visible-scene section index list.
The collision table is at header offsets `0x28`/`0x2c`/`0x30`; the visible
scene table is at `0x3c`/`0x40`/`0x44`. Each layout entry points to a count
and a list of unsigned 16-bit section indices. The original game inflates
only the sections named for the selected layout.

The importer follows the same per-layout lists rather than reading the full
city directory. Collision vertices with a `0xffff` halfword occur at shared
branch boundaries; they mark those boundaries but are not the layout-selection
mechanism.

Layouts also share sections, so one section can hold barriers for a branch
that another layout drives through. Each polygon's halfword at plus `0x02`
holds flags. Before a race, USA `0x80035118` sets the low four bits of the
rejection mask at `0x8007EF4C` to `1 << layout`. `func_8002703C` skips every
face whose flags share a bit with that mask. For example, Hawaii B's barriers
across its own route carry `0x1a` or `0x1b`, and both values include bit 1.
The importer omits those faces from course sections. The sky is drawn without
`func_8002703C`, so it keeps every face.

Inside an inflated visible section, the first fixed model descriptor starts at
the section-information offset plus `0x08`. The byte at plus `0x1e` counts
additional fixed model descriptors, and the word at plus `0x18` points to the
first additional 16-byte descriptor. These detail models are fixed world
geometry, not camera-facing object instances. Treating them as billboards
rotates branch-closing barriers around their origins as the camera moves, which
can make a barrier appear across the open driving line.

## Car lighting

Lamborghini lights each car from the collision triangle beneath it. USA
`0x800102D4` reads the three vertex colours at plus `0x0c` and scales the
circuit's directional lights by `(r + g + b) / 512`, at most one. The
ambient term of the open-road light set is `(2, 2, 2)`, so this scale sets
almost all of the car's brightness. Stock collision vertices are the visible
road, so the car follows the road art.

The importer gives each collision vertex the colour of the visible WDC road
a quarter of the way in from that edge. WDC's road combiner multiplies the
texture by the vertex colour, as Lamborghini's does. Sunlit courses such as
Les Gets therefore light the car fully, and shaded Kyoto keeps it dim. A
vertex with no WDC road beneath it keeps Circuit 1's open-road grey.

Circuit 1's waypoint event halfword at plus `0x0a` marks its tunnel entries
with 3 and exits with 4. USA `0x80028380` switches cars to the tunnel lamp
lights between them. Imported courses clear those two events, because WDC
scenery carries its own lighting.

## Video gamma

Lamborghini turns on the N64 video interface's gamma, which lifts dark colours,
and its cars, HUD and effects are drawn for it. WDC lets the player choose. Each
frame, USA `0x80024D38` turns the gamma on or off by the byte at `0x80099982`. That
byte is the **gamma correct** line of WDC's options, and it is off in the ROM.
`0x8000154C` also turns the gamma off when the video mode changes. One frame has
only one video mode. The port keeps Lamborghini's mode and draws the WDC scenery
and sky with an exponent that offsets the gamma.

An exponent of 2.2 cancels the gamma, which is WDC with the option off (0%
brightness). An exponent of 1 leaves the gamma alone, which is WDC with it on
(100%).

The default of 80% uses 1.24. It gives WDC roads the same average brightness as
Lamborghini's. This is the median brightness of the road beside the car on the
starting grid, from 0 to 1, over the six stock circuits and layout A of the ten
WDC locations:

| Scenery | Mean | Darkest | Brightest |
| --- | ---: | ---: | ---: |
| Stock circuits | 0.43 | 0.32 | 0.64 |
| WDC at 0% | 0.24 | 0.09 | 0.40 |
| WDC at 60% | 0.37 | 0.19 | 0.54 |
| WDC at 80% | 0.43 | 0.25 | 0.60 |
| WDC at 100% | 0.51 | 0.33 | 0.66 |

The 100% row was measured on rendered frames. The others are computed from it with
the exponent. Frames of Hawaii A and Les Gets A at 60% matched the computed values
to within 0.001.

WDC itself was run beside it, in the World Driver Championship recompilation with
the option off. The road behind the car on Hawaii A, Les Gets A and Sydney A had a
median of 0.185, 0.294 and 0.373. The imported tracks at 0% have 0.172, 0.302 and
0.374. The cameras of the two games differ a little.

These frames came from Mesa's llvmpipe in a test build. The normal build crashes in
llvmpipe on these tracks, before and after this change: the driver reads a buffer
through an empty descriptor once every pixel of a block has left the shader. The
test build moves the shader's early exits to its end.

The normal build's shader was checked with Lamborghini's art. A whole frame of circuit 1
was marked with an exponent of 2.2 and compared with the colours computed from the same
frame without it. 92% of the colour values matched to within one step of 255, and every
one of the 19,809 black values stayed black. The others are where surfaces blend: edges,
the car's shadow and the see-through parts of the HUD, because each layer gets the
exponent before it is blended. Direct3D 12, Metal and a physical GPU were not run.

`SceneLists` marks its surfaces with `G_SETCONVERT`, which neither game's
scenery needs, and patch 0081 applies the exponent in RT64's raster shader. The
software renderer does not read it and shows this scenery at full gamma.

## Turn arrows

Lamborghini authors its turn arrows as waypoint events. When a car reaches a
waypoint, USA `0x8002A294` dispatches its event. Events 20 to 25 store
`event - 20` as the player's turn arrow and show it for 45 frames. Icons 0, 1
and 2 are the green, yellow and red arrows for a gentle, medium and sharp
right-hand bend. `0x80058048` mirrors the same textures for icons 3, 4 and 5,
the left-hand bends. Events 26 and 27 show the pit signs.

Circuit 1's arrows describe Circuit 1, so imported courses replace them.
After installing a course, the game thread clears events 20 to 25 and finds
the bends on the 250 main-loop waypoints. It resamples the loop every 2 m and
measures curvature across 20 m on each side. A bend is a stretch curving
tighter than a 250 m radius; same-side stretches less than 10 m apart join. A
bend under 35° gets no arrow. From 64° it is medium, and from 120° it is
sharp. A bend of at least 64° whose tightest radius is 26 m or less is also
sharp. The arrow goes on the waypoint nearest 46 m before the bend begins. If
that waypoint holds another event, the arrow moves to a free waypoint at most
two away. The pit lane repeats an arrow on its waypoint within 20 m.
`tools/track_bundle.py` applies the same rule, and `tests/wdc_player_interop.py`
checks that both importers write the same events for every course.

These numbers come from the six stock circuits, measured the same way from
race save-states. On the stock circuits, the rule chooses the authored arrow,
or no arrow, for 107 of 149 bends. Most differences are one severity step.
The median authored arrow stands 46 m before its bend begins.

## Return to the stock circuits

On desktop, go to **Settings > Mods > World Driver Championship tracks**,
select **Manage**, then **Disable**. Restart the game to apply the change.
On Android, return to the launcher and disable the tracks before starting the
game. You can re-enable the prepared courses without your ROM. If the prepared
data is damaged or outdated, setup asks you to choose the ROM again.

On desktop, the standalone WDC mod and Track Lab packages take precedence if
enabled. Turn off the standalone package in **Settings > Mods** before starting
the game, or restart without the Track Lab launch option.

To remove the prepared data, close the game and delete
`mod_config/wdc/wdc-courses.bin` from your current profile. The game moves
existing course data there automatically when possible. If an older
`wdc-courses.bin` remains at the top of your profile, delete it too. Android
stores the cache in the app’s private storage.
