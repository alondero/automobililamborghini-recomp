# Recovered geometry and race helpers

Status: **behavioral source**. The game links this source instead of the recompiled original.
Track and object geometry, small race helpers and the boot threads.

## Proof

`tests/test_<unit>_parity.cpp` runs each compiled function and its ROM original on the same memory. It compares every
ordered service call, all RAM outside the stack, and the result. Both outcomes of every original branch must occur, except those
listed here as impossible. [The race core page](race-core-source.md) describes the method and its limits. The comparison is not a
driving test. `tests/recovered_bodies.json` records the measured boundaries, and `tests/test_recovered_evidence.py` measures them again.

Start-up threads, the ROM read and the controller thread. The main thread is in
[boot_loader.c](../guest/boot_loader.c).

| Thread | Id | Priority | Record | Stack top | Entry |
|---|---:|---:|---|---|---|
| Idle | 1 | 10, then 0 | `0x80091CD0` | `0x80093E80` | `BootIdleThread` |
| Main | 3 | 107 | `0x80093E80` | `0x80096030` | `BootLoadInitialAssets` |
| Controller | 6 | 126 | `0x80096030` | `0x800981E0` | `func_8000A5FC` |

- `BootMain` creates the idle thread. The idle thread starts the ROM reader at
  priority 150, creates the main thread and then waits for ever. The port turns that
  endless loop into a pause of the thread.
- The main thread stays stopped when the word at `0x80088DB8` is not zero. It is zero
  in the ROM. No code that writes it was found.
- `func_80008E08` drops the target range from the data cache, starts one ROM read,
  waits for it, and empties the scheduler's messages.
- `func_8000A520` drops the retraces that came during the read. Finished graphics
  tasks still lower the task count. Message type 5 takes a controller read; nothing
  that sends type 5 was found.
- `func_8000A5FC` passes the end of each serial transfer on. Message `0x10E1` is a
  controller read and goes to queue `0x80098240`. Any other goes to `0x80112658`.

`BootClearDMATable`, runtime `0x80000400`, stays generated code. It clears memory from
`0x8008FCD0`, sets the stack pointer and jumps to `BootMain`. C cannot set the stack
pointer.

**Original bug kept.** The controller thread sends the address of its own copy of the
message, not the message. The main thread ignores the value. Whether every reader of
`0x80112658` does is not verified. The address depends on the stack frame, so it differs
from the original; the test checks that it points at the current message.

**Proof limits.** The two endless threads are compared up to a stop: the idle thread at its
pause, the controller thread after 23 messages. No outcome is unreachable.

Requests that silence the race.

- `func_80008ECC` stops the sounds of the four players, the nearest car's engine and the
  two fuel sounds, then turns the four motors off (request 5). It asks for every stop.
- `func_80009008` stops the same sounds, but only those in use. The game update calls it
  in every state except the running race. It leaves the motors alone.
- `func_80008E90` also stops the song, and sets game state 5.

| Sounds | Use |
|---|---|
| 62 to 65 | Players' engines |
| 63 | Also the nearest computer car, with one or two players; flag `0x800A2BF4` |
| 66 to 69, 70 to 73, 74 to 77 | One each for a player; the use of each group is not recovered here |
| 46, 84 | Fuel flow of the two pit places |

The order of the groups is 62, 66, 74, 70 for each player. The counter at `0x800986D8` ends
at 4. No outcome is unreachable.

## Empty functions

`guest/empty_functions.c` holds 56 entries of eight bytes: a return and an empty delay slot. No call, branch or stored pointer in the ROM reaches one. What they were for is unknown.

Puffs of tire smoke and spray. [smoke.c](../guest/smoke.c) draws them.

Three lists have 30 puffs of `0x40` bytes each, at `0x800A4860`. The free list starts at
`0x800B6738` and the list in use at `0x800B6748`. A new puff takes a free record, or the oldest
one when none is free.

Each puff runs a small script. Eleven script pointers are at `0x80089714`, one for each
ground surface; four scripts exist.
A script is a list of words:

| Command | Words after it | Effect |
|---:|---:|---|
| 0 | 0 | Frees the puff; ends the step |
| 1 | 0 | Ends the step without keeping the place, and sets the wait to -1 |
| 2 | 0 | Keeps the place; ends the step |
| 3 | 1 | Changes to another script |
| 4, 5 | 1 | Jumps to a word of the script |
| 6 | 1 | Sets the wait |
| 7 | 1 | Sets the image |
| 8 | 0 | Takes the next image |
| 11 | 3 | Moves the puff |
| 15 | 1 | Sets the scale; the word is 65536 times the scale |
| Other | 0 | Nothing |

The ROM's scripts use only 0, 2, 6, 7 and 15.

**Likely original bug kept.** A wait of `n` should last `n` updates. The loop instead stays on the
same puff until the wait is over. So every update runs one script step, and the wait only
repeats the drift `n` times within it.

**Unreachable outcomes** in `func_80031998`:

- `0x80030E1C` taken: a puff in the list whose script is -1. The original would repeat for ever,
  so no comparison is possible. The source stops there too. The vehicle step sets the script
  to the number of the ground surface under the wheel, right after it starts the puff.
- `0x80031178` taken: the end flag is not zero. The flag was set to zero earlier in the same pass.

`func_80031998` and `func_80031960` call the recovered `func_80013F88` in the oracle too.
The field at `+0x14` is not known; its only seen value is 0. The fixtures include one puff with
none free, which the pool of 30 cannot produce.

Two helpers on the ground plane.

**`func_80014AC0`** tells whether the point at `0x8009884C`, `0x800988D8` is outside the edge
from vertex `a` to vertex `b`. Vertex `c` is the third corner. It returns 1 when the point and
`c` are on different sides. A point exactly on the edge is inside when `c` is on the left or on
the line, and outside when `c` is on the right. The callers know this: a neighbour is searched
from either side. The function also leaves the first corner (`0x800988E4`, `0x80098CD0`), the
edge (`0x800A2BBC`, `0x800A2BC4`), and `c` and the point from that corner (`0x800A2BC8`,
`0x800A2BD0`, `0x800A2BD4`, `0x800A2BDC`). Wall collision reads the edge.

**`func_80037F5C`** returns the direction of a vector in degrees, from 0 to 360. It does not
divide or call the math library. It moves the vector into the first quadrant, then turns it by
45 degrees, 22.5 degrees and so on, ten times, while its first part is below the cosine of the
step. The table is at `0x800899F0`: cosine, sine, degrees and an unused word. The steps end at
0.088 degrees. The vector must have length 1; other lengths give a wrong angle. The last step's
sine, cosine and first part stay in `0x800CE7C0`, `0x800CE7C8` and `0x800CE788`.

The fixtures use points on edges and corners, vectors on the axes, negative zero and lengths
other than 1. They do not use NaN, which the recompiled code rejects. No outcome is unreachable.

Storage of the skid marks that [skid_marks.c](../guest/skid_marks.c) grows and draws.

Sixteen trails, four wheels for each of four players, have 16 pieces of `0x40` bytes each at
`0x800BB080`. Pieces in use form a list from the newest (`0x800BF080`) to the oldest. Free
pieces form a list that starts at `0x800BF0A0`. Both use the field at `+2`.

- `func_80015044` empties every trail. Race setup calls it. It also prepares the 1,024
  vertices of each of the two frame buffers at `0x801675D0`: texture place 512, 1024 and black.
- `func_80015E90` takes a free piece for the current trail, or the oldest one when none is free.
- `func_800161AC` places the new piece at the wheel. Its start is 32 units wide. Its end is one
  unit further along the direction.

The vertices at `0x801675D0` are not route or waypoint links, as older notes said. The fixtures
include one piece in use with none free. The game cannot make that list; the original handles it.
No outcome is unreachable.

## USA lap counters and road signs

Source: `guest/race_signs.c`. The 2D dispatcher calls the four functions on the game
thread while a race runs.

### What it does

- `func_80058464`: LAP, then the lap and the lap count below it, in the chrome font.
- `func_80058530`: the same on one line in the small font. It stops at the last lap;
  the large one does not.
- `func_80058C48`: the arrow that warns of a curve. Kinds 0, 1 and 2 are a gentle
  (green), medium (yellow) and sharp (red) curve to the right. Kinds 3, 4 and 5 are the
  same to the left.
- `func_80059564`: the blue PIT sign. Side 0 stands left of x and points down and left.
  Side 1 stands right of x and points down and right.

The pictures were decoded from the ROM to confirm these meanings.

### Data

| Address | Meaning |
|---|---|
| `0x80166F08` | Two pit signs: texture and palette address. 32 by 32 pixels, 4 bits |
| `0x80166F18` | Six curve arrows, same form. 40 by 40 pixels, 8 bits |
| `0x8013E73C` | The word LAP |
| `0x80098830` | Texels for each pixel times 1024. Left behind as in the original |

The arrow table holds the same three pictures twice. A left arrow is a right arrow
drawn from its last column to its first. Positions are quarter pixels, 12 bits wide,
so a corner outside the screen on the left or top wraps.

### Unreachable outcomes

18 outcomes belong to the conversion of a float to an unsigned number. The original
converts once, and tries again when the value is 2^31 or more. A corner is a halfword
plus the size of the picture, at most a few hundred quarter pixels at the scales the
callers use (up to 1.0), so the first attempt never fails. Six conversions have three
such outcomes each:

- `func_80058C48`: `0x8005857C`, `0x80058624`, `0x800587A0`, `0x8005885C` not taken;
  `0x800585B0`, `0x80058658`, `0x800587D4`, `0x80058890` either way.
- `func_80059564`: `0x80058E78`, `0x80058F20` not taken; `0x80058EAC`, `0x80058F54`
  either way.

The test uses scales from 0.04 to 3. A scale of 0 is not tested; no caller passes it.

## Pit entry

[guest/pit_entry.c](../guest/pit_entry.c) holds `func_8006AB20`, runtime `0x80069F20..0x80069FC0`. The track
triggers call it when a player's car reaches the pit lane. The argument is the player, counted from 0. Only its
low halfword counts.

It marks the pit entry as pending (`0x8020FBCC`, one byte per player), resets the pit display through
`func_80070E48`, and sets the player's pit clock (`0x80098850`, stride 8) to zero. It then sets `0x80229C88` to 62
and the update counter `0x80229C84` to 0.

`func_8006AE7C` passes `0x80229C88` as the first argument of `func_800671F8`, which plays a sound.

The main loop runs the clock at `0x80098850` only while the racer's pit view is 1 or 2.

The function has no conditional branches. The test checks the order of the writes around the reset call.

Pit sounds, and two functions that nothing calls. No call or pointer to `func_8006ABD8` or
`func_8006AE7C` was found in the ROM.

- **`func_8006B320`** counts a player's mistakes in the pits from 1 to 6 at `0x8020FBB8`. The
  second, fourth and sixth play sounds 50, 47 and 31. The number stays in `0x80229C80`.
- **`func_8006AE7C`** is the engine pitch of a car that pulls away. Its state is at
  `0x801E9EB0` and its gear at `0x801E9EB4`. The driver revs the engine for 17 of every 512
  retraces. The start comes 31 updates after the player's fourth pit step. The pitch then rises
  to 1.3 in each of five gears, more slowly in each gear.
- **`func_8006ABD8`** steps a camera path at `0x8020F698`. A key has a time, a camera place, a
  target and a roll. The key with time 222 repeats until the player has finished. The function
  works out the camera's up direction from the roll, but keeps nothing.

`func_80070E48` divides by the word at `0x801E9EB4`. That word is this gear, not a frame rate.

**Suspected original bug kept.** The path has 37 keys, but the count at `0x8008C350` is 43. The
path would run into other data after its end. It is not called, so this has no effect.

**Unreachable outcome** in `func_8006AE7C`: `0x8006A514` not taken. It corrects the conversion of
a gear of 2^31 or more, but the gear was set to 1 just before.
