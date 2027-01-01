# USA race helper source replacements

Status: **Implemented**. Fifty-one USA functions are guest C, in
twenty-eight source files. The race core calls most of them. The shared oracle method,
record layouts and limits are in [race core source](race-core-source.md).

| Source | Symbol | Runtime entry | Size | Purpose | Updates | Calls | Branches |
|---|---|---|---:|---|---:|---:|---:|
| [object_lists.c](../guest/object_lists.c) | `func_80011710` | `0x80010B10` | `0x3CC` | Empties the object, part and matrix-block pools | 64 | 64 | 8 |
|  | `func_80011ADC` | `0x80010EDC` | `0x48C` | Frees an object | 6,000 | 0 | 20 |
|  | `func_80012E7C` | `0x8001227C` | `0x31C` | Adds a part after a given part | 4,000 | 0 | 4 |
|  | `func_800131A8` | `0x800125A8` | `0x178` | Frees the part after a given part | 4,000 | 0 | 6 |
|  | `func_80013328` | `0x80012728` | `0x6B4` | Spawns a car, its reflection and its shadow | 2,000 | 10,000 | 0 |
| [car_effects.c](../guest/car_effects.c) | `func_80029DCC` | `0x800291CC` | `0x2A4` | Brake pressed: adds or brightens the brake part | 4,000 | 1,940 | 8 |
|  | `func_8002A070` | `0x80029470` | `0x1B8` | Brake released: fades and frees it | 4,000 | 481 | 4 |
|  | `func_8002807C` | `0x8002747C` | `0x1D4` | Updates every car's shadow | 600 | 81,450 | 14 |
|  | `func_80014D50` | `0x80014150` | `0x2F4` | Fits one shadow to the ground | 1,500 | 45,000 | 2 |
| [car_pose.c](../guest/car_pose.c) | `func_80037780` | `0x80036B80` | `0x440` | Turns a point from car axes to world axes | 8,000 | 24,200 | 6 |
|  | `func_80037BC0` | `0x80036FC0` | `0x39C` | Sets pitch and roll from the ground normal | 8,000 | 16,000 | 8 |
| [field_roster.c](../guest/field_roster.c) | `func_8000637C` | `0x8000577C` | `0x2A8` | Draws the computer cars' models | 4,000 | 37,784 | 16 |
| [track_ground.c](../guest/track_ground.c) | `func_80010ED4` | `0x800102D4` | `0x83C` | Brightness of the ground under a car | 6,000 | 24,000 | 12 |
|  | `func_80014100` | `0x80013500` | `0x290` | Finds the ground triangle under a point | 6,000 | 51,651 | 18 |
|  | `func_80014390` | `0x80013790` | `0x730` | Ground height under a point | 6,000 | 63,651 | 14 |
|  | `func_8005A7B0` | `0x80059BB0` | `0x4D4` | Finds the first wall towards a point | 6,000 | 55,814 | 18 |
| [race_readouts.c](../guest/race_readouts.c) | `func_800583B8` | `0x800577B8` | `0xAC` | Draws the place and field size | 1,000 | 2,000 | 0 |
|  | `func_80058614` | `0x80057A14` | `0x15C` | Draws the speed and its unit | 1,000 | 3,000 | 2 |
|  | `func_80058770` | `0x80057B70` | `0x4D8` | Draws the gear and the shift gate | 2,000 | 3,770 | 6 |
| [pit_wheels.c](../guest/pit_wheels.c) | `func_8006D6C0` | `0x8006CAC0` | `0x1E4` | Draws pit wheel station 2 | 500 | 1,500 | 0 |
|  | `func_8006D8A4` | `0x8006CCA4` | `0x1E0` | Draws pit wheel station 1 | 500 | 1,500 | 0 |
|  | `func_8006E26C` | `0x8006D66C` | `0x1E4` | Draws pit wheel station 3 | 500 | 1,500 | 0 |
|  | `func_8006E450` | `0x8006D850` | `0x1E0` | Draws pit wheel station 4 | 500 | 1,500 | 0 |
|  | `func_80070E48` | `0x80070248` | `0x1B0` | Resets a player's pit display | 1,000 | 0 | 6 |
| [menu_scene.c](../guest/menu_scene.c) | `func_800389A4` | `0x80037DA4` | `0x234` | Sets up the menu scene | 64 | 256 | 0 |
| [task_submit.c](../guest/task_submit.c) | `func_80006018` | `0x80005418` | `0x364` | Fills in and sends the frame's graphics task | 1,000 | 7,000 | 0 |
| [car_sounds.c](../guest/car_sounds.c) | `func_800256C0` | `0x80024AC0` | `0x174` | Updates each player's tire sound | 500 | 473 | 4 |
|  | `func_80025834` | `0x80024C34` | `0x9F8` | Plays one car's tire sound | 8,000 | 9,090 | 52 |
| [lap_times.c](../guest/lap_times.c) | `func_8002A228` | `0x80029628` | `0xC6C` | Counts and times a lap, and saves a lap record | 16,000 | 3,034 | 60 |
| [best_races.c](../guest/best_races.c) | `func_800400EC` | `0x8003F4EC` | `0x104` | Done button of name entry | 1,000 | 2,000 | 8 |
|  | `func_800401F0` | `0x8003F5F0` | `0x668` | Enters a time in the best five | 4,000 | 4,000 | 34 |
|  | `func_80041538` | `0x80040938` | `0x244` | Done button of the standings | 4,000 | 7,066 | 24 |
| [car_contact.c](../guest/car_contact.c) | `func_800657CC` | `0x80064BCC` | `0x1444` | Moves cars through the contact solver, with the crash sound and rumble | 4,000 | 328,950 | 75 |
| [menu_setup.c](../guest/menu_setup.c) | `func_8003CD84` | `0x8003C184` | `0x18FC` | Prepares a menu or results screen when it opens | 6,800 | 9,046 | 120 |
| [skid_marks.c](../guest/skid_marks.c) | `func_800152BC` | `0x800146BC` | `0xBD4` | Lays skid marks behind each car | 4,000 | 156,008 | 21 |
|  | `func_800165FC` | `0x800159FC` | `0xAC8` | Draws the skid marks | 4,000 | 213,570 | 13 |
| [smoke.c](../guest/smoke.c) | `func_8000F068` | `0x8000E468` | `0x1270` | Draws tire smoke and spray | 6,000 | 59,720 | 19 |
| [sky.c](../guest/sky.c) | `func_800102D8` | `0x8000F6D8` | `0xBFC` | Draws the sky panorama | 3,000 | 21,000 | 22 |
| [sun_flare.c](../guest/sun_flare.c) | `func_80036854` | `0x80035C54` | `0xF2C` | Draws the lens flare | 1,500 | 3,664 | 51 |
| [menu_flag.c](../guest/menu_flag.c) | `func_8004384C` | `0x80042C4C` | `0x15E0` | Draws the waving flag behind the menus | 2,000 | 24,000 | 6 |
| [large_font.c](../guest/large_font.c) | `func_8004C070` | `0x8004B470` | `0xC44` | Draws text in the large font | 5,000 | 9,778 | 36 |
| [minimap.c](../guest/minimap.c) | `func_80054FFC` | `0x800543FC` | `0x131C` | Draws the race map | 4,000 | 20,089 | 12 |
| [finish_banner.c](../guest/finish_banner.c) | `func_80059C2C` | `0x8005902C` | `0xB80` | Slides in the finishing place | 8,000 | 19,322 | 30 |
| [circuit_menu.c](../guest/circuit_menu.c) | `func_8003E998` | `0x8003DD98` | `0x94` | Left arrow of the circuit selector | 4,000 | 4,000 | 6 |
|  | `func_8003EA34` | `0x8003DE34` | `0x94` | Right arrow | 4,000 | 4,000 | 6 |
|  | `func_80044E2C` | `0x8004422C` | `0x6B0` | Draws the map of a circuit | 4,000 | 20,000 | 2 |
| [unpack.c](../guest/unpack.c) | `func_80068390` | `0x80067790` | `0x1380` | Unpacks a packed asset from ROM to RAM | 2,000 | 4,750 | 170 |
| [rev_counter.c](../guest/rev_counter.c) | `func_80056318` | `0x80055718` | `0x20A0` | Draws the rev counter with its speed, gear and shift light | 4,000 | 20,000 | 18 |
| [contact_solver.c](../guest/contact_solver.c) | `func_80060DE4` | `0x800601E4` | `0x1A70` | Gives touching cars new velocities and moves them apart | 4,000 | 247,679 | 106 |
| [pit_crew.c](../guest/pit_crew.c) | `func_80071A10` | `0x80070E10` | `0x14E8` | Moves and draws one jointed figure or tool in the pits | 24,000 | 190,076 | 173 |
| [cloth.c](../guest/cloth.c) | `func_80045BDC` | `0x80044FDC` | `0x2AFC` | Moves and draws the waving cloth of the menus and the tracks | 2,000 | 755,328 | 117 |

The last three columns count oracle updates, compared service calls and reached
branch outcomes. Every branch outcome is reached except the ones that cannot happen,
which the tests name. The helpers before the drawing functions have nine. Seven are in `func_800657CC`: six for a sound balance of
2^31 or more, and one for a rumble above 2 after a limit of 1.6. Two are in
`func_8003CD84`, for an empty field inside a loop over that field. The drawing
functions have 35: 17 in the lens flare, eight in the large font (the division by an
empty string's length), eight in the menu flag (checks of a constant division), and one
each in the skid marks and the smoke. The last five rows
have 72. In the cloth, 63 need a cloth without knots, a normal of 2^31 or more, or a normal that
points away from the viewer. Six need a bit of the unpacker's offset to be clear when it
is always set. Two belong to an empty group of cars that still moves, and one to a
negative tick. All run on the game thread.

## The five largest bodies

These were the largest USA functions that were still recompiled ROM code. They had no
hook, so the port's behavior does not change.

- **Unpacker.** The format matches the one of the DOS packer DIET, including its
  `9D 89 "dlz"` mark and 17-byte header. The third argument is a limit on the output
  bytes; 0 or less means none. The result is the number of bytes written. The parity
  test also unpacks the 18 marked files in the ROM.
- **Rev counter.** The needle turns 0.0225 degrees for each rev/min and starts at
  -45. The shift light fades in from 100 rev/min below the shift speed.
- **Contact solver.** A contact is between two cars (kind 2), in a group of touching
  cars (kind 4), or in a group with one car that also has a contact of its own
  (kind 5). A group gets its velocities from one system of linear equations. Records are in
  [car_bodies.h](../guest/car_bodies.h).
- **Pit crew.** One actor has key frames with flags for loops, waits, sounds and
  hidden parts. Each joint has a place, a turn and a pose matrix.
- **Cloth.** Two round waves and one flat wave move a grid of knots. The edge at
  the pole keeps a quarter of the movement.

What a wall does to a group of kind 5 is not verified. The contact table only shows
that the extra contact names the same car twice.

## Hooks removed

The generation input held 455 hooks and 405 instruction patches before this
change. It now holds [none of either](race-core-source.md). Most of the removed
hooks relocated [race table](race-fields.md) references. The rest served the port
features below.

| Port feature | Before | Now |
|---|---|---|
| Pools of 64 objects, 128 parts and 32 matrix blocks | Nine patched constants | Named sizes in [object_lists.h](../guest/object_lists.h) |
| Mod event when the pools empty | Hook at the entry | `SCENE_RESET` request |
| Computer cars chosen by the player | Hook at the entry | `lambo_race_roster()` |
| Shadows and contacts for more than twelve cars | Three hooks on comparisons | `is_car()` in [object_lists.h](../guest/object_lists.h) |
| Row origins beyond 16 bits, for imported tracks | Twelve hooks | `row_origin()` in [track_ground.c](../guest/track_ground.c) |
| Places and field sizes of two digits | Hook after the text | [hud_decimal.h](../guest/hud_decimal.h), shared with the [2D dispatcher](hud-dispatch-source.md) |
| Display list preparation and capture before a task is sent | Hook before the send | `lambo_task_publish()` |
| [Saved player name](player-names.md) | Hooks at two entries, before a lap record and before the editor measures the name | `lambo_name_save()`, `lambo_name_restore()` and `lambo_name_seed()` |
| [Reverse circuits always open](race-modes.md) | Hooks in four setup screens | `lambo_get_reverse_tracks()` |
| Digits 0 and 7 to 9 in the large font | Four patched constants and a hook | `lambo_get_digit_texture()` |
| Repeated racer colours on the map in larger fields | Hook on the palette index | A mask in [minimap.c](../guest/minimap.c) |
| Map scale of imported courses | Two hooks | `lambo_get_map_percent()` |
| Lens flare hidden by rain | Hook at the entry | `lambo_is_sun_hidden()` |
| Widescreen lens flare and sky | Four hooks | The flare writes its own bracket ([extended_gbi.h](../guest/extended_gbi.h)); the sky sends the `SKY_BEGIN` and `SKY_END` requests |
| [Emitter spans](rt-provenance.md) for the shadow probe | Six hooks | `lambo_emitter_begin()` and `lambo_emitter_end()` |
| Imported courses in the circuit selector | Hooks at three entries | `lambo_course_step()` and `lambo_wdc_draw_name()` |
| No points after sixth place in larger fields | Hook on the table read | A comparison in [menu_setup.c](../guest/menu_setup.c) |

`lambo_race_roster()` has the identity `0x8F000080` and returns nonzero when the
host filled the roster. The original draw is then skipped. The row origins use
the scene builder's existing `lambo_scene_row_residual()`.

`lambo_task_publish()` has the identity `0x8F000084` and takes the task address.
`lambo_name_save()` is `0x8F000088`. `lambo_name_restore()` is `0x8F00008C` and
takes the zero-based player. `lambo_name_seed()` is `0x8F000098`. All four are in
[lambo_menu_seams.cpp](../src/lambo_menu_seams.cpp). The send goes to the
runtime's `osSendMesg_recomp`, bound at `0x8F000090`. The plain name belongs to a
native function with other arguments, so guest source must not call it.
`lambo_get_reverse_tracks()` is `0x8F000094` and returns nonzero while the
Reverse circuits setting is Always open. The guest asks only when the player has not earned the reverse tracks.

| Call | Identity | Result |
|---|---|---|
| `lambo_emitter_begin(entry)`, `lambo_emitter_end(entry)` | `0x8F00009C`, `0x8F0000A0` | None. The argument is the original entry address. |
| `lambo_get_map_percent()` | `0x8F0000A4` | Map scale in percent, 100 for a stock course. |
| `lambo_get_digit_texture(digit, address)` | `0x8F0000A8` | Address of the picture to draw. |
| `lambo_is_sun_hidden()` | `0x8F0000AC` | Nonzero while it rains. It also records the flare's art for the shadow probe. |
| `lambo_get_sun_line(part, authored)` | `0x8F00015C` | Where the sun is in the port's [sky](sky-panorama.md): part 0 is its distance across the view, part 1 the sky pitch that gives its height. The authored value for any other sky. |
| `lambo_course_step(step)` | `0x8F0000EC` | None. The host moves its own selection, and sets the circuit that the usual step then ends on. |
| `lambo_wdc_draw_name(circuit)` | `0x8F0000F0` | None. It draws the title of a selected imported course. |

A hook in `func_8004384C` was removed without a replacement. It was meant to move the
race map's outline, but this function only draws the menu background. See
[HUD.md](HUD.md).

## Original behavior kept on purpose

- The original reads only the low halfword of a 16-bit argument, and its callers
  do not always extend it. The replacements take a word and narrow it.
- The three walks across the ground triangles are near copies, with these
  differences. `func_80014390` stops only at a neighbour of exactly -1; the
  others stop at any negative one. `func_8005A7B0` passes the second edge's
  vertices in order; the others pass them in reverse.
- A walk also stops when it would step back to the triangle it came from.
- `func_80013328` keeps the number of the first object it spawns, the car. The
  shadow belongs to the car too, not to the reflection.
- Loop counters and working values stay in their fixed globals. Other functions
  read some of them: `func_80014390` leaves its triangle in `0x800CE684` and
  `0x800986A4`.

- `func_80006018` writes back the wrong addresses for the second task slot, and
  passes one negative size. Neither has an effect in the port, which has no data
  cache.
- `func_80025834` reads the second rear tire only when the first does not spin.
  Otherwise it compares the first with the value left in `0x800987E0`.
- In a tunnel, the same function turns a playing tire sound's echo on and off in
  alternate updates.
- In `func_80041538` a new record by player 1 skips player 2's time. The screen
  then reads the place left in `0x800987E0` by other code.
- `func_800657CC` measures crash loudness from the last body it entered. That is
  the first car spawned, so player 1's. The balance also follows only player 1's
  camera.
- `func_8003CD84` leaves the round number at 1 on the championship screen. The
  car screens set it back to 0.
- Side by side, the finishing place of both players slides with player 1's clock.
- `func_8004C070` divides by the length of its text, and stops on an empty one. The
  replacement draws nothing instead.
- `func_80060DE4` takes the second car's x speed from the first car's z speed when it
  tests whether two turning cars approach each other.
- For a group, the same function compares its step with 150 where a limit looks
  intended. The step is then either 0 or 150.
- `func_80045BDC` turns back the first round wave when the second one reaches the end
  of its path.
- The same function turns every negative part of a normal into 255.
- `func_8003CD84` ranks the standings by taking 300 points from each racer it has
  placed, then gives them all back.

## Boundary findings

`func_80036854`, the lens flare, was declared `0x136C` bytes long. It ends at
`0x80036B80`, so its size is `0xF2C`. The extra bytes were `func_80037780`, which
the port therefore compiled twice. The stubbed fragment `func_80037510` inside the
flare overran the same end by `0x28` bytes and is now `0x270` bytes long.

The menu item table holds the addresses of `func_800400EC` and `func_80041538`, at
ROM `0x14A8A4` and `0x14A964`. Those two have no direct caller; the menu calls them
through the table.

`func_8003CD84` selects its screen with a table of 31 addresses at `0x8008E268`.
All of them are inside the function.

Thirty-five older split symbols inside these ranges have no direct caller. The
registry records them as absorbed.

## Verification

~~~text
ctest --test-dir build -R "game_states|boot_loader|sound_effects|circuit_menu|unpack|rev_counter|contact_solver|pit_crew|cloth|frame_seams|car_height_contact|object_lists|car_effects|car_pose|field_roster|track_ground|race_readouts|pit_wheels|menu_scene|task_submit|car_sounds|lap_times|best_races|car_contact|menu_setup|skid_marks|smoke|sky|sun_flare|menu_flag|large_font|minimap|finish_banner|race_seams|menu_seams|player_records|race_field|cheats" --output-on-failure
python -m unittest tests.test_race_core_evidence tests.test_race_field_patches
~~~

These checks passed on the Windows build with no generated hook. Only the menu-to-race
route used the real renderer:

- Ten game scenarios: the harness smoke, a time trial on each of the six circuits, the
  options walk, the pool callers, and the route from the menu into a race.
- `tools/run_runtime_acceptance.py --headless`: fields of 2, 6 and 16 cars, and a
  championship that carries its points into round two.
- `tools/check_guest_source_mods.py`: every replacement can be hooked, and a second
  replacement of the same function is refused.
- `tools/check_mod_support.py`, `tools/check_jp_weather_mod.py` and
  `tools/check_guest_menu_walk.py`.

The pit wheel stations and the wall search are covered by the oracle and not by
a named game run. Three rendered pictures were checked by eye in a 1600 by 900 window:
two of a one-player race and one of a two-player race on circuit 1. The minimap, dial,
LAP and RANK blocks, sky and car shadow were in place. The engine sound trace showed
player and nearby cars, but nobody listened to it. Android, Miyoo, three and four
players and a physical controller were not checked.

A Linux (GCC) build checked the five largest bodies, all headless:

- The six time trials, the harness smoke, the options walk and the pool callers passed.
  The route from the menu into a race needs a renderer and was not run there.
- Fields of 2, 6 and 16 cars passed. The championship passed for player places 1, 10, 12
  and 16.
- The build before and after the change drew the same 32 frames in replays of circuits
  1, 2, 4 and 6. A 16-car race had the same cars, racers and car bodies. A pit stop
  that a debugger forced had the same 33 frames.
- `tools/check_guest_source_mods.py` passed all 80 cases.

The championship check loads a save state while the game still starts, and that
sometimes crashes the original loader thread. It crashed in 10 of 16 loads before the
change and in 7 of 16 after it. Two runs after the change also passed their limit of
50 seconds, and one before it was still running after 66 seconds. A normal run takes
under 30 seconds. The cause is not known. See the limits in
[lambo_savestate.c](../src/lambo_savestate.c).
