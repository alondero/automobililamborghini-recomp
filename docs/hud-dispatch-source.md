# USA 2D dispatcher source replacement

Status: **Implemented** USA guest C with 15,750 deterministic ROM-oracle
updates. This replaces the complete per-frame 2D dispatcher declared as
`func_80050860`. It is behavioral source, not a byte-matched build of the
original source.

## Boundary and evidence

[guest/hud_dispatch.c](../guest/hud_dispatch.c) reconstructs `func_80050860`,
runtime `0x8004FC60..0x80053A4C`, ROM `0x50860..0x5464C` (3,963 instructions,
`0x3DEC` bytes). The body SHA-256 is
`c4ddc32132a2b4c3b72ddb47d399db86fc96b6afe5eaec38a076e81877a699a5` on the USA
ROM with SHA-256
`CAB2467684A58BC19C787423D704A961AA497629763367D9FE691172DE58591C`.

Stage 0 findings, each checked by
[tests/test_hud_dispatch_evidence.py](../tests/test_hud_dispatch_evidence.py):

| Item | Evidence |
|---|---|
| Frame | One `0x140`-byte frame. `ra` is saved at `0x34`, `s2`/`s1`/`s0` at `0x30`/`0x2C`/`0x28`. One matching epilogue and one return, at `0x80053A44`. |
| Stack use | Outgoing arguments reach `0x18(sp)` at most (the seven-word call to `func_80056318`). The rest of the frame holds display-list command pointers and temporaries. |
| Incoming edges | One direct call, at `0x800053F4` inside the frame builder `func_800030F8`. No static branch enters the body from outside it. |
| Branch structure | 181 static branches to 148 distinct targets, all inside the body. No jump table, no interior prologue, no tail-call-shaped edge, no escape from the declared range. |
| Entry pointers | No stored or materialized pointer to the entry. Eight isolated ROM words outside the code segment hold a value inside the range; none is table-like. They are treated as asset bytes. |
| Outgoing calls | 156 direct calls to 17 functions (table below). No indirect call. |
| Phase and thread | Game thread, once per frame, after `func_800030F8` has emitted the 3D scene. |

Indirect callers are not established by a static scan. The source replacement
keeps the original entry for indirect callers and runtime mod hooks. The older
split fragments `func_80053A4C`, `func_80053C2C`, `func_80053FCC` and
`func_800543FC` are absorbed by the generator's split-merge record.

M2C assisted control-flow recovery. Its output was rewritten into helper
functions with byte-explicit guest accesses. The independent ROM oracle is the
behavioral check, not the decompiler output.

### Outgoing calls

Call counts are static call sites in the ROM body. Names are limited to what
the call sites and existing project documents show.

| Callee | Sites | Arguments seen at the call sites |
|---|---|---|
| `func_8004D468` | 51 | string pointer, x, y, flag. Small-font text. |
| `func_8004C070` | 15 | string pointer, x, y, float scale, alpha. Scaled text. |
| `func_8004DB08` | 15 | value, digit count, flag. Writes digits to the text buffer. |
| `func_8005464C` | 14 | three halfwords. Writes a formatted string to the text buffer. |
| `func_8004CCB4` | 12 | string pointer, x, y, flag. Chrome-font text. |
| `func_80054FFC` | 6 | float x, float y, two raw words, float scale, flag. Minimap overlay. |
| `func_80058530` | 6 | lap, x, y. |
| `func_800583B8` | 5 | rank, x, y. RANK block. |
| `func_80058464` | 5 | lap, x, y. LAP block. |
| `func_80058C48` | 5 | value, x, y, float scale. |
| `func_800717E0` | 5 | player index. Alternate dial. |
| `func_80066F84` | 5 | sound, volume, pitch, pan, zero. |
| `func_80059C2C` | 4 | player index, flag, float scale, x, y. |
| `func_80056318` | 3 | player index, x, y, speed, engine speed, shift speed, gear. [Rev counter](race-helpers-source.md). |
| `func_80058614` | 2 | racer, x, y. Two-player speed text. |
| `func_80058770` | 2 | racer, x, y. Two-player place text. |
| `func_80059564` | 1 | value, x, y, value, float. |

## Guest data contract

[guest/hud_dispatch.h](../guest/hud_dispatch.h) declares the accessors, the
relocated table bases and the address bindings. All accesses compile for the
big-endian MIPS guest and are never cast over host RDRAM. Unknown storage keeps
its address as its name, and unknown record fields stay raw offsets.

Persistent inputs:

- Race mode s16 `0x800CE6B4`, player count s16 `0x800CE6A4`, active channel
  s16 `0x800CE6AA`, two-player layout s16 `0x800CE7BC`, unit flag s16
  `0x800CE802`, menu state s16 `0x800CE808`, and the s16 pair `0x800CE6B0` /
  `0x800CE7C4` that gates and counts the opening sequence.
- Racer records at `0x80902000`, stride `0x84`: halfwords `+0x02`, rank
  `+0x04`, place `+0x06`, lap `+0x08`, `+0x50`.
- Vehicle records at `0x80910000`, stride `0x10C`: halfword `+0x12`, words
  `+0x40/+0x44`, speed s32 `+0x90`, halfwords `+0x9E` and `+0xA8`.
- The racer-to-body s16 map at `0x80901100`.
- String pointer tables at `0x8013E6BC` and `0x8013E720`, the per-category
  halfword at `0x8013E0F2` (stride `0x34`), the time halfword runs near
  `0x80098760..0x800988F0` and `0x80098CAA`, and ROM float and double constants
  at `0x8008E558..0x8008E5C0`.
- Button halfwords at `0x800A3A00` (one per controller) and the menu
  controller index s16 `0x800A39DA`.

Persistent outputs:

- The shared display-list cursor `0x800A39CC` and the commands written through
  it. Each command is eight bytes.
- The text scratch buffer `0x801797E0`.
- Message slots `0x800986B0[4]` and their timers `0x800986C0[4]`, the timers
  `0x800986E0[4]`, `0x80098700` and `0x800987E8[4]`.
- Sequence state `0x80098718`, `0x80098728` and the float `0x800CE790`.
- Menu cursor `0x800CE810` and the seven enable halfwords at `0x801797D0`. The port's replay
  has the one that the original leaves empty. Its photo mode has none and is offered with
  the replay.
- Button halfwords `0x800A3A00[]` (bits cleared) and `0x800A39F8[]` (the same
  bits set).
- Opening sequence: counter `0x800CE7C4`, state `0x800CE6B0`, vehicle halfword
  `+0x9E` and racer float `+0x38`.
- Scratch halfwords the original also leaves behind: `0x8009869C`,
  `0x800986A0`, `0x800986C8`, `0x800986D8`, `0x800986E8`, `0x800986F8`,
  `0x80098730` and `0x80098830`. The replacement stores the same final values.

The relocation relationships are: racers `0x800A5EE8 -> 0x80902000`, vehicles
`0x800B69A8 -> 0x80910000`, and the racer-to-body map
`0x800CE818 -> 0x80901100`. The original body made 103 references to those
three tables. The guest source reads the relocated tables directly.

## Host seams

The dispatcher used to carry 180 generated hooks and 103 instruction patches:
103 table relocations and 77 presentation hooks. All are removed from the
generation inputs. The guest source reaches the host through five manual
guest calls and nothing else.

### `lambo_hud_anchor(request)`, `0x8F000050`

One `enum hud_anchor` value from [guest/hud_anchor.h](../guest/hud_anchor.h)
in `a0`. The wrapper in `src/lambo_hud.cpp` maps each value to one existing
function in `src/lambo_hud_widescreen.c`. Those functions append extended
display-list commands through the shared cursor, and the bracket resets shift
matrices that the bracketed emitter loaded. An unknown value is ignored. The
call passes no guest pointer.

| Request | Purpose |
|---|---|
| `SPLIT_WIDE_END` | First action of the dispatcher. Ends the wide viewport state the frame builder set for 3P/4P quadrants. |
| `PIN_LEFT`, `PIN_RIGHT`, `PIN_RESET` | Edge pin bracket around one or more emitters. |
| `MINIMAP_PIN`, `MINIMAP_PIN_2P`, `MINIMAP_RESET` | Left-edge bracket around the minimap overlay. |
| `QUAD_TEXT_BEGIN`, `QUAD_TEXT_END` | One full-width scissor around the 3P/4P section. The end request is sent on every non-demo path and is guarded on the host. |
| `QUAD_LEFT`, `QUAD_RIGHT`, `QUAD_QUARTER_LEFT`, `QUAD_QUARTER_RIGHT`, `QUAD_NONE` | Sticky alignment switches inside that scissor. |
| `QUAD_PANEL_PIN`, `QUAD_PANEL_RESET` | Bracket around the 3P map panel. |

Ordering is equivalent to the removed hooks, including their quirks. A hook at
a branch-target label ran on every path that reached the label, so some resets
ran without a pin and some `QUAD_NONE` requests repeated. The guest source
sends the same requests in the same places, and the host keeps its existing
guards for unpaired resets. The oracle freezes all 69 former hook addresses,
and the parity harness compares the ordered requests and the resulting command
bytes at 4:3, 16:9 and 21:9.

No generated hook moves HUD geometry. `func_8004384C` used to carry one, meant
for the minimap outline. That function draws the menu background, so the hook is
gone; see [HUD.md](HUD.md). The frame builder is guest source as well and sends
its own requests; see [game-flow-source.md](game-flow-source.md).

### `lambo_hud_blue_bar_removed()`, `0x8F000054`

Returns 1 in `v0` when **Hide blue HUD bar** is on. The guest writes
the decorative strip call (`G_DL` to `0x80167170`) at both original sites,
asks the host, and turns its own command into `G_SPNOOP` when told to. The
cursor and neighbouring commands do not move. The host no longer writes that
command. The setting is read every frame.

### `lambo_get_tire_display()`, `0x8F000150`

Returns 1 in `v0` when the [tyre condition display](tire-display.md) is on.
Only `draw_tire_display()` asks, once per frame in races with pit stops. The
dispatcher calls that function after the message timers and before the pause
menu. With the setting off it writes nothing.

### `lambo_hud_style()`, `0x8F00017C`

Returns a value of `enum hud_style` from [guest/hud_style.h](../guest/hud_style.h) in
`v0`. For any style but `HUD_STYLE_ORIGINAL`, and outside the demo, `hud_drop_commands()`
moves the display-list cursor back to where the dispatcher found it. The dispatcher has
run in full by then, so its timers and the pause menu advance as usual. The
[native race display](modern-hud.md) draws instead. Without a frontend the answer is
always `HUD_STYLE_ORIGINAL`.

### `lambo_quick_restart()`, `0x8F000190`

Returns 1 in `v0` when [quick restart](quick-restart.md) is on. The pause menu then shows
RESTART in every race.

### Two-digit places

The place text shown in the one-player place sequence is formatted as a
decimal string in guest source, replacing the former `lambo_field_rank_text`
hooks at `0x800508C8` and `0x80050A14`. Places 0 to 9 give the retail bytes.
For places 10 and above the number moves 20 pixels left and its suffix
20 pixels right, as the removed hooks did. `lambo_field_rank_text` is still
used by `func_800583B8`. The 3P/4P quadrant rank digits
keep the retail single character.

### Other overlays

The car select info card is drawn by a call in the [state dispatcher](game-states-source.md),
outside this function. The tyre condition display is the only port overlay
drawn from inside it.

No host input sampling, file I/O, renderer policy or mutable host gameplay
state is owned by this function.

## Verification

[The oracle builder](../tests/build_hud_reference.py) checks the ROM and body
digests and rebuilds the complete original body with N64Recomp. It applies the
103 table relocations and a frozen copy of the 77 former presentation hooks.
It does not read the production hook or patch lists.

[The parity harness](../tests/test_hud_dispatch_parity.cpp) runs the compiled
guest replacement and the oracle side by side over 6,675 fixtures and 15,750
updates. For every update it compares:

- all RAM, which includes the display-list command bytes, the text buffer and
  every persistent output. Only compiler-owned stack scratch at
  `0x7FE000..0x7FF020` is excluded;
- the ordered calls to the 17 emitters with their arguments, the text buffer
  contents at each call, and the cursor position at each call;
- the ordered presentation requests and strip queries.

The presentation requests run the production code in
`src/lambo_hud_widescreen.c` and `src/lambo_hud.cpp`. The emitters are
deterministic stubs. Stubs for the dial, alternate dial and minimap also load
matrices, so the bracket resets have matrices to shift.

Coverage:

- Structured matrix: race modes 0 to 4 (mode 0 is time trial, mode 4 the demo
  text path), player counts 0 to 5, both two-player layouts, menu states 0 to
  2, fields of 6 and 16 entrants, and all 16 combinations of the `+0x02` and
  `+0x50` racer states for the first two players.
- Opening sequence: every counter value from -4 to 300 in states 1 to 3.
- 2,400 random fixtures of three updates each over every input the body
  reads, including places 0 to 17 and out-of-range values, both unit flags,
  all place-sequence steps, message and timer values, and button patterns.
- Strip on and off, and aspect 4:3, 16:9 and 21:9, across all of the above.
- A snapshot replay restores RAM after one update and requires the next update
  to produce identical state and calls.

The harness fails if any of the 17 emitters, any of the 16 requests, either
strip state or a two-digit place was never exercised. Six deliberate source
mutations (a dropped reset, a dropped repeat request, a wrong button mask, a
wrong timer comparison, a reordered text write and a changed float constant)
were each detected during development.

Limits: the emitters' own output and the rendered picture are outside this
fixture. Rendered output is supplementary evidence only; see
[HUD architecture](HUD.md).

~~~text
cmake --build build --target lambo_hud_dispatch_parity_tests
ctest --test-dir build -R "lambo_hud_(dispatch_parity|blue_bar|bracket_pairing)" --output-on-failure
python -m unittest tests.test_hud_dispatch_evidence tests.test_hud_blue_bar_rom tests.test_hud_2p_speed_pin
~~~

`lambo_hud_blue_bar` checks the o32 ABI of all three manual calls.

### Runtime mods

`src/register_overlays.cpp` keeps the original entry `0x8004FC60` in the
runtime's base function table with its size. That lets the runtime redirect a
mod's entry and return hooks to the compiled guest bytes, and report an
ordinary replacement as a base-recomp conflict.
`tests/test_decompilation_progress.py` requires an entry there for every
registered replacement.

The guest-source smoke package requires two completed entry/return hook pairs
on `func_80050860` during a race and includes an ordinary-replacement conflict
case for it. Both passed in the headless game on 2026-12-21; see
[the fixture notes](../tests/mods/guest_source/README.md).

### Headless game runs

On 2026-12-21 a Windows/MinGW build ran these headless scenarios to race state
8 with every replay frame verified: `harness-smoke` and
`circuit-1-time-trial-car-0` (one-player time trial), and temporary copies of
the smoke scenario for one-player race modes 1 and 3 and for two, three and
four players. They show the dispatcher runs each layout in the real game
without a fault. The headless capture does not draw HUD text or textures, so
they are not a visual check. No windowed or widescreen picture was inspected
for this change.

A Japanese body is not installed or claimed by this USA change.
