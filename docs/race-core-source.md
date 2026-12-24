# USA race core source replacements

Status: **Implemented**. Nine USA race functions and the menu screens are guest C.
Each has its own ROM-oracle parity test. They are behavioral source, not a byte-matched build of
the original source, and they are not meant to change the game.

| Page | Symbol | Runtime range | Size | Oracle updates |
|---|---|---|---:|---:|
| [Race cameras](race-camera-source.md) | `func_80032450` | `0x80031850..0x80035C54` | `0x4404` | 12,000 |
| [Race setup](race-setup-source.md) | `boot_pad_apply_calibration` | `0x80005A24..0x80008208` | `0x27E4` | 3,000 |
| [Wall collision](wall-collision-source.md) | `func_8005AC84` | `0x8005A084..0x8005DA60` | `0x39DC` | 12,800 |
| [Engine, gearbox and fuel](engine-update-source.md) | `func_8002622C` | `0x8002562C..0x8002747C` | `0x1E50` | 6,400 |
| [Track triggers](track-triggers-source.md) | `func_8002AE94` | `0x8002A294..0x8002C77C` | `0x24E8` | 14,800 |
| [Object spawner](object-spawn-source.md) | `func_80011F70` | `0x80011370..0x8001227C` | `0xF0C` | 8,000 |
| [Vehicle movement](vehicle-motion-source.md) | `func_800170C4` | `0x800164C4..0x8001911C` | `0x2C58` | 16,000 |
| [Pace control](pace-control-source.md) | `func_80009158` | `0x80008558..0x80009920` | `0x13C8` | 24,000 |
| [Waypoint progress](route-progress-source.md) | `func_80028250` | `0x80027650..0x800291CC` | `0x1B7C` | 12,000 |
| [Menu screens](menu-screens-source.md) | `func_80038D6C` | `0x8003816C..0x8003C184` | `0x4018` | 14,700 |

The first five were one change and the last five the next. Text below calls them
the first and second group.

ROM offsets are the runtime address less `0x80000000` plus `0xC00`. The USA ROM
SHA-256 is `CAB2467684A58BC19C787423D704A961AA497629763367D9FE691172DE58591C`.

## Why these functions

The ranking used one measure: how many generated hooks still patched each
function. Every hook ties the port to an instruction address inside ROM-derived
code. Before this work the generation input held 1,550 hooks. The first group
held 673 of them, more than any other five: 653 references to relocated
[race tables](race-fields.md) and 20 port features. Two absorbed split fragments
held 85 more, which left 792. These bodies also own state that
players and mods care about: the camera, the starting grid, walls, the engine
and race progress.

The second group was the next five by the same count. It held 361 hooks. The
input then held 455, because 24 of the 361 belong to `func_80012E7C`, which the
[object spawner](object-spawn-source.md) no longer covers.

A third change took the [race helpers](race-helpers-source.md), chosen by hooks
per instruction, three short menu bodies, the car contact step and the menu
setup. It left 82 hooks. A fourth took nine drawing functions and left 22 hooks and
two instruction patches. A fifth took the last ten hooked bodies: the main loop and
the [state dispatcher](game-states-source.md), the five
[sound-effect requests](engine-audio.md) and the
[circuit selector](race-helpers-source.md). The USA input now has no hook and no
instruction patch, and [a test](../tests/test_no_generated_hooks.py) keeps it so.

The last instruction patch had no replacement. It removed a comparison in
`func_80060464`, which an early audit had taken for a level-of-detail test. That
function pairs cars for contacts, and measures their distance on the flat. The
comparison is its height check: without it, a car on a bridge touched the cars
below. [A regression test](../tests/test_car_height_contact.cpp) runs the recompiled
function.

## Boundary findings

[tests/test_race_core_evidence.py](../tests/test_race_core_evidence.py) checks
the ROM and body hashes, ranges, frames, static callers, direct calls, wiring
and documented constants. Each body has one frame, one return
and no static branch that leaves it. Only the menu setup has a jump table. The only built pointer
to an entry starts the main thread, and the only stored ones are four
[menu buttons](race-helpers-source.md). A static scan does not establish indirect callers. The
replacements keep the original entries for those and for runtime mod hooks.

The declared symbol sizes had errors, now corrected:

- `boot_pad_apply_calibration` and `func_8002622C` were four bytes short. The
  missing word was the delay slot of the return.
- `func_8005AC84` was `0x20C` bytes too long. It ran into the next fragment.
- `func_8005E52C` was declared `0x340` bytes long and covered the start of an
  independent function, `func_8005E660`. It is now `0x134`.
- `func_80011F70` was `0x31C` bytes too long and hid `func_80012E7C`. The port
  ran that function as an empty stub. See
  [object spawner](object-spawn-source.md#a-wrong-boundary-hid-a-missing-function).

Nineteen older split symbols after or inside these ranges had no direct caller.
The registry records them as absorbed.

The sources were written by hand from instruction listings. No decompiler output
was used.

## Guest data contract

The records and globals come from the
[shared guest headers](decompilation.md#shared-guest-headers), and
[guest/race_world.h](../guest/race_world.h) adds the track, the race times and
the race services. Sizes and offsets are asserted. All accesses
compile for the big-endian MIPS guest and are never cast over host RDRAM. A
`field_XX` or `D_XXXXXXXX` name has a recovered width and place only.

| Record | Base and stride |
|---|---|
| Vehicle | `0x80910000`, `0x10C` |
| Racer, indexed by channel from 1 | `0x80902000`, `0x84` |
| Model part; a car's are its wheels | `0x80918000`, `0x40` |
| Channel to vehicle map, s16 | `0x80901100` |
| Camera tables, one entry per channel | `0x80900000`, one `0x100` page each |
| Engine row, by car category | `0x8013E0F0`, `0x34` |
| Waypoint, through a pointer at `0x800BF1C8` | `0x10` |
| Sector, through a pointer at `0x800BF1C4` | `0x10` |
| Track vertex, through a pointer at `0x800BF1C0` | `0x10` |
| Track segment, through a pointer at `0x800BF1D0` | `0x40` |
| Visibility row, through a pointer at `0x800CE678` | `0x14` |
| [Track header](race-setup-source.md#records), through a pointer at `0x80098238` | `0x294`, one |
| Car shape, by car category | `0x8013E310`, `0x60`: wheels, wall corners and contact corners |
| Car model | `0x8013D490`, `0x18` |
| Route | `0x80121750`, `0x10` |
| Pit box | `0x801E9ECC`, `0x30` per circuit, `0x10` per box |

The first five use the port's [expanded race tables](race-fields.md). The
sources read them directly, so the relocation hooks and instruction patches are
gone from the generation inputs. Tuning constants keep their USA ROM addresses,
one for each use in the original.

The original keeps loop counters and working values in fixed globals. Called
functions can read or change them. The sources store and reload each one where a
called function could see it.

## Host seams

Of the functions on this page, only race setup and the race cameras call the host. The calls replace hooks that
used to sit at fixed instruction addresses. All run synchronously on the game
thread. None passes a guest pointer. The adapters are in
[src/lambo_race_seams.cpp](../src/lambo_race_seams.cpp).

| Guest call | Identity | Result |
|---|---|---|
| `lambo_race_seam(request)` | `0x8F000070` | None. See the requests below. |
| `lambo_race_camera_distance(authored)` | `0x8F000074` | The distance to use, in world units. The authored value unless a [camera setting](configuration.md) applies. |
| `lambo_race_camera_height(authored)` | `0x8F000078` | The height to use, in world units. Same rule. |
| `lambo_race_camera_view(channel, authored)` | `0x8F000150` | The view to use, 0 to 3. See [player camera](race-camera-source.md#player-camera). |
| `lambo_race_camera_orbit(channel, part)` | `0x8F000154` | One part of the player's camera movement, or 0. |
| `lambo_race_grid_slot(entrant, authored)` | `0x8F00007C` | The start record to use. The authored index for a stock field. |
| `lambo_race_roster()` | `0x8F000080` | Nonzero when the host chose the computer cars. |

Requests are listed in [guest/race_seam.h](../guest/race_seam.h). The values are
append-only. The host ignores an unknown request.

| Request | Moment | Host work |
|---|---|---|
| `SETUP_BEGIN` | setup entry | Clears the extra race storage and applies the field setting. |
| `FIELD_COUNT` | after the field size is stored, modes 1 to 3 | May raise a one-player field to the [chosen size](race-fields.md). |
| `TRACK_LOADED` | right after the track header pointer is stored | [Track Lab](TRACK_LAB.md) corrections, then the imported-course reset, then the [rain](rain.md) cache reset. |
| `GRID_BEGIN`, `GRID_END` | around the grid loop | Points the track header at a temporary copy for larger fields, then restores it. |
| `CAMERA_DONE` | once after every camera update | Renderer probe for the sun. |
| `SCENE_RESET` | entry of the [pool reset](race-helpers-source.md) | Mod events that end the previous race. |

## Verification

[The oracle builder](../tests/build_race_core_reference.py) checks the ROM and
body digests, then rebuilds each original body with N64Recomp. It does not read
the production hook or patch lists. The hooks each body had before this change
are frozen in the builder, so the comparison covers the host seams too.

Each test runs the compiled guest and the oracle on identical memory. After
every update it compares:

- all test RAM outside the guest stack. The two compilers place temporaries
  differently there;
- every ordered service call with its arguments, and the memory the service
  could see at that call.

The oracle also reports the outcome of every conditional branch. A test fails if
its fixtures miss an outcome that the test does not name as unreachable:

| Test | Branch outcomes reached | Service calls compared | Named as unreachable |
|---|---:|---:|---|
| Race cameras | 111 | 184,644 | Paths for a negative distance or an overflowing unsigned conversion; race phase 0 after the intro camera took it. |
| Race setup | 80 | 384,531 | None. |
| Wall collision | 164 | 166,383 | Overflow paths of a pan conversion that stays in 0..128; two searches over an empty contact list. |
| Engine | 86 | 41,716 | None. |
| Track triggers | 205 | 8,250 | A reversed checkpoint number below zero. |
| Object spawner | 33 | 2,800 | One; see its page. |
| Vehicle movement | 91 | 201,442 | Seven; see its page. |
| Pace control | 104 | None; it calls nothing. | Two; see its page. |
| Waypoint progress | 110 | 126,922 | Two; see its page. |
| Menu screens | 242 | 140,932 | Four; see its page. |

[tests/test_race_seams.cpp](../tests/test_race_seams.cpp) checks each host
adapter, its registers and the order of the `TRACK_LOADED` work.

Removing the hooks changed no other function. With all the bodies restored to
the generator's input, the full relocation inventory matches its earlier pinned
fingerprint.

### Game runs

On 2026-12-22 a Linux build (GCC) with the USA ROM and both groups passed these
headless runs:

| Run | Covers |
|---|---|
| `harness-smoke` and the time-trial replays for circuits 1 to 6 | Driven time trials; every replay frame verified. |
| `tools/run_runtime_acceptance.py --headless` | Moving fields of 2, 6 and 16 cars, and championship results into round two. |
| `tools/check_guest_menu_walk.py`, `native-options-walk` and `mod-pool-callers` | The normal menu route, both car arrows, every port option screen and a race start from the menu. |
| `tools/check_guest_source_mods.py` | All 22 cases, including entry and return hooks and replacement conflicts for these functions. |

The oracle's called functions are stand-ins, so one further comparison used the
real ones. The executable from before both changes and the new one drove the same
eight replays with the vehicle trace on:

| Mode | Circuit | Players | Vehicle records |
|---|---:|---:|---:|
| Time trial | 1 | 1 | 600 |
| Arcade | 1 | 1 | 3,600 |
| Single race | 5 | 1 | 3,600 |
| Single race, reversed | 3 | 1 | 3,600 |
| Championship | 2 | 2 | 2,400 |
| Single race | 4 | 4 | 2,400 |
| Single race, long replay | 2 | 1 | 10,980 |
| Arcade, long replay | 6 | 1 | 12,978 |

With `func_80012E7C` still stubbed, all 40,158 traced vehicle records were
identical in every byte. A RAM snapshot late in each race had identical relocated
race tables, which hold the racers, cameras, vehicles and wheel parts. Emitting
that function then changed 190 records in two of the eight replays, for the
reason given on the [object spawner](object-spawn-source.md) page. The changed
runs repeat exactly.

Other RAM varies between two runs of the same executable, mostly in audio and
thread state. Two differences did repeat. The game thread's stack holds other
leftovers, because the two compilers lay out their frames differently. Unused
bytes in queued audio events are filled from that stack.

The championship step of the acceptance run loads a save state. That load can
freeze the game after one update. It is older than this work: with the same two
save files, the executable from before both changes froze in three of four tries.
The new one froze in two of four and completed the others.

### Limits

- The oracle tests use deterministic stand-ins for called functions.
- No fixture uses a NaN input.
- No race was driven to a natural finish. The finish, pit and results paths are
  covered by the oracle only.
- The menu runs check screen changes and options, not the drawn text.
- No rendered image, sound output, Windows, Android, Miyoo or physical
  controller was checked for this change.

## Runtime mods

[src/register_overlays.cpp](../src/register_overlays.cpp) keeps the
original entries and sizes in the runtime's base function table. Mods can hook
the functions, and an ordinary replacement reports a conflict. The
[guest-source smoke package](../tests/mods/guest_source/README.md) covers both.

## Regions

These pages describe the USA functions. The Japanese generation input keeps its
original bodies and hooks. No Japanese behavior is claimed.
