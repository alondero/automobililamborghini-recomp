# USA race setup source replacement

Status: **Implemented**. [guest/race_setup.c](../guest/race_setup.c) replaces the
complete function `boot_pad_apply_calibration`, runtime
`0x80005A24..0x80008208`, body SHA-256
`59036992e1ab5da1ec6b792d0e9e9aedc34e471ec2a7912129b7d441b4b5dd24`.
The shared oracle method, host seams, game runs, limits and record layouts are in
[race core source](race-core-source.md).

The symbol name is an early mistake. The function has nothing to do with a
controller. The name stays because mods, tools and the symbol table use it.

## What it does

The state dispatcher calls it once, from `0x80001E6C` in game state 7, when a
race, championship round or attract race starts. In order, it:

1. applies the mode's rules: circuit, laps, difficulty, direction, pit stops and
   field size;
2. copies the time to beat for this circuit, direction and difficulty;
3. loads the circuit data and textures from ROM, and starts the music;
4. resets the controllers, object pool, race phase and per-player displays;
5. points every camera at the finish line and sets the sky;
6. adds the track as object channel 0 and resets every racer;
7. places each entrant on the grid with its camera behind it;
8. adds the trigger lines. Arcade gets the checkpoints; other modes only the
   finish line;
9. adds five scenery objects on circuit index 3.

| Mode | Rules |
|---|---|
| 0 time trial | One car, 30 laps, no pit stops. |
| 1 arcade | Four laps, no pit stops, forward. Later rounds carry over the time left and add the Arcade checkpoint bonus. |
| 2 single race | Menu choices. Pit stops only with one or two players. |
| 3 championship | The choices for the round. The first round clears the points. |
| 4 attract | Six cars, no pit stops, forward. |

Modes 1 to 3 start six cars for one player and four otherwise. A
[larger field](race-fields.md) replaces the one-player count.

## Records

| Record | Base and stride |
|---|---|
| Start record | track header `+0x14`, `0x1C`, 16 records; reversed ones start at index 8 |
| Environment | track header `+0x1D4`, `0x1C`, 4 records; index 2 for three or four players, plus 1 in a tunnel |
| Trigger line | `0x80121390`, `0xA0` per circuit, `0x14` per line, ended by event -1 |
| Car model | `0x8013D490`, `0x18` |
| Lap records | `0x800A4172` for races, `0x800A4616` for time trials; `0x108` per difficulty, `0x30` per direction, 8 bytes per circuit |

The track header pointer is u32 `0x80098238`. The header is `0x294` bytes long and
its fields fill it without a gap:

| Offset | Content |
|---|---|
| `+0x00` | Pointers to the segments, visibility rows, waypoints, collision triangles and vertices |
| `+0x14` | Start records |
| `+0x1D4` | Environments: light pointer, sun direction and heading, fog |
| `+0x244` | Two reflection images, then two palettes: outside and inside a tunnel |
| `+0x254` | Sky textures, two rows of eight |

The visibility rows end where the waypoints start.
[guest/race_world.h](../guest/race_world.h) declares it as `TrackHeader`.

## Port features in this function

The three loops that reset racers, cameras and points cover 17 entries for the
port's 16 cars. Three patched immediates did this before. The other features are
requests to the host.

| Former hook | Now |
|---|---|
| `0x80005A24` | `SETUP_BEGIN` |
| `0x80005AE0`, `0x80005C94`, `0x80005D78` | `FIELD_COUNT` |
| `0x80006094` | `TRACK_LOADED` |
| `0x8000700C`, `0x80007D8C` | `GRID_BEGIN`, `GRID_END` |
| `0x80007048`, `0x8000709C` | `lambo_race_grid_slot` |
| `0x80007CF4`, `0x80007D4C` | camera distance behind the car, X and Z |

Further calls let the player choose more of a race. With the settings off, each one answers
what the original does.

| Call | What it decides |
|---|---|
| `lambo_race_grid_place` | The [grid order](rivals.md): which entrant starts where |
| `lambo_car_paint` | The textures of a [painted car](paint-shop.md) |
| `lambo_lap_record` | The time to beat on a [course](race-modes.md) that the save has no record of |
| `add_ghost_car()` | The [ghost](ghosts-and-replay.md), in the scene but outside the field |

## Verification

~~~text
cmake --build build --target lambo_race_setup_parity_tests
ctest --test-dir build -R lambo_race_setup_parity --output-on-failure
python -m unittest tests.test_race_core_evidence
~~~
