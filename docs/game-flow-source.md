# USA race frame state machine source replacement

Status: **Implemented** USA guest C with 17,194 deterministic ROM-oracle
updates. This replaces the complete function declared as `func_800030F8`: the
once-per-frame race update, pause menu, race-phase machine and frame builder.
It is behavioral source, not a byte-matched build of the original source.

## Boundary and evidence

[guest/game_flow.c](../guest/game_flow.c) reconstructs `func_800030F8`, runtime
`0x800024F8..0x80005418`, ROM `0x30F8..0x6018` (3,016 instructions, `0x2F20`
bytes). The body SHA-256 is
`8e7a775cc2f875aac1e80c7117f0093e5b66f5b02c835b0f55ba7b8885120eb0` on the USA
ROM with SHA-256
`CAB2467684A58BC19C787423D704A961AA497629763367D9FE691172DE58591C`.

Stage 0 findings, each checked by
[tests/test_game_flow_evidence.py](../tests/test_game_flow_evidence.py):

| Item | Evidence |
|---|---|
| Frame | One `0xE8`-byte frame. `ra` is saved at `0x2C`, `s1`/`s0` at `0x28`/`0x24`. One matching epilogue and one return, at `0x80005410`. |
| Stack use | Outgoing arguments reach `0x18(sp)` at most. |
| Incoming edges | One direct call, at `0x80001E80` in the top-level dispatcher `func_800028D0`. No static branch enters the body from outside it. |
| Branch structure | 212 static branches to 143 distinct targets, all inside the body. No interior prologue, tail-call-shaped edge or escape. |
| Jump tables | Three, all inside the body: pause cursor `0x8008D6B0` (7 entries), player-count projection `0x8008D6CC` (5) and player-count viewport `0x8008D6E8` (5). |
| Entry pointers | No stored or materialized pointer to the entry. Seventeen isolated ROM words outside the code segment hold a value inside the range; none is table-like. They are treated as asset bytes. |
| Outgoing calls | 60 direct calls to 28 functions. No indirect call. |
| Older split pieces | `func_80003258`, `func_80005398`, `func_80005418`, `func_8000577C` and `func_80005A24` are absorbed by the generator's split-merge record. They have no symbol of their own. |

A static scan does not establish indirect callers. The replacement keeps the
original entry for indirect callers and runtime mod hooks.

M2C assisted control-flow recovery. Its output was checked against the full
instruction listing and rewritten into helper functions. The independent ROM
oracle is the behavioral check, not the decompiler output.

## Place in the top-level dispatcher

`func_800028D0` reads the state word s16 `0x800CE6AC` and jumps through a
16-entry table at `0x8008D610`. Entry `N-1` serves state `N`.

- State 7 enters at `0x80001E6C`. It calls the race loader
  `boot_pad_apply_calibration` (runtime `0x80005A24`, now [guest source](race-setup-source.md)), stores 8 in the state
  word, and falls through to state 8 in the same frame.
- State 8 enters at `0x80001E80`, the only call to this function.

So the loader always completes before the first race frame, the state word is 8
whenever this body runs from its static caller, and a transition stored here
takes effect on the next dispatch. The loader and the dispatcher stay original
code. The race clock blocks in `BootLoadInitialAssets` also stay there; this
replacement does not move timer ownership.

### Host interception

Every host control that can change the state word runs in `func_800028D0`
before the table read, not in this body:

| Address | Host action |
|---|---|
| `0x80001CD0` | Reset, then developer warp, then the state-7 wait for queued graphics tasks. Reset and the wait can skip the whole dispatch. |
| `0x80001CD4` | Save-state capture or restore. |
| `0x80001CD8` | Replay input, measurement traces and the mod frame event. |
| `0x800024E8` | End of dispatch, after this function returned. |

A warp, reset or restore therefore never lands in the middle of a race frame.
The function keeps no state outside guest RAM, so a restored snapshot
reproduces the next frame. That is a statement about this function only. It is
not a claim that save states are safe in general.

## State contract

Names below are limited to what the body and existing project documents show.
Other storage keeps its address as its name in
[guest/game_flow.h](../guest/game_flow.h).

### Frame order

1. Select the task slot, set the cursor, and reset the per-task counters.
2. If the pause state is 0 and the phase is not 1: update both vehicle lists,
   rumble, the nearest engine sound, and three further race services. Otherwise
   call only `func_8002807C`.
3. Call `func_800152BC`. Rank the field in phase 3 when not paused.
4. Run the pause state, then the race phase. Either can store the next state.
5. Build the projections and the environment commands.
6. Draw each viewport, or one spectator view when there are no players.
7. Draw the lens flare (fewer than two players, not circuit index 4), then the
   [2D layer](hud-dispatch-source.md).

The frame is always built, including on the frame that stores a new state.

### Race phase, s16 `0x800CE6B0`

| Phase | Behavior here |
|---|---|
| 1 | Leaving. The race is not updated. When the fade reaches zero, go to state 5. |
| 2 | Countdown. No action in this body. |
| 3 | Racing. Only the attract race (mode 4) counts `0x800CE780` down, fades, and goes to state 5. |
| 4 | Count `0x800CE6B2` down. The fade starts at `0x21`. State 5 at zero. |
| 5 | Count down. At zero the fade starts by itself for 3P/4P or arcade. When faded, advance the round. |

Advancing a round (phase 5) first copies the live rank into every unset place:

| Mode | Result |
|---|---|
| 1 | Next circuit through state 7, or state 11 after the third race. |
| 2 | State 9. |
| 3 | State 9 while s16 `0x800CE6B6` is at least the round; otherwise state 5. |
| 0, 4 | No state change. |

### Pause state, s16 `0x800CE808`

| Value | Behavior |
|---|---|
| 0 | START opens the pause menu for the lowest pressing port. In the attract race or phase 1 it leaves; in phases 4 and 5 it starts the fade. |
| 1 | Menu. The confirm buttons act on cursor u16 `0x800CE810`. |
| 2 | View adjustment. Stick samples move the chase distance (200 to 3500) and heading. |
| 3 | Set the player count to 0. |

Menu cursor: 0 continue, 1 restart (round minus one, state 7), 2 retire (state
9, or 15 for 3P/4P), 3 view adjustment, 4 two-player split direction, 6 leave
(phase 1). Entry 5 does nothing.

Two behaviors are kept because the original has them:

- Pause state 3 tests for one player right after storing zero, so its second
  branch can never run. The guest source omits the dead branch and says so.
- A zero fog range stops at the original's divide guard. The guest traps in the
  same place.

### Persistent storage

- Inputs also read: field size s16 `0x800CE7AC`, circuit index s16
  `0x800CE794`, reversed flag s16 `0x800CE7A8`, two-player layout s16
  `0x800CE7BC`, fog range s16 `0x800A39C0/C2`, fog colour u8
  `0x800A39C4..C6`, the track header pointer `0x80098238`, and pit-box records
  of 16 bytes at `0x801E9ECC` (three per circuit).
- Racer records at `0x80902000`, stride `0x84`: state `+0x00`, live rank
  `+0x04`, result place `+0x06`, laps `+0x0A`, progress float `+0x1C`, pit view
  `+0x50`. Vehicle records at `0x80910000`, stride `0x10C`: channel `+0x0E`,
  position floats `+0x14/+0x1C`.
- Outputs: the state, phase, pause, round and circuit words above; the fade
  halfwords `0x800A2D04/06/08`; button halfwords `0x800A39F8[]` and
  `0x800A3A00[]`; rumble words `0x800A3A30[]` and `0x800A3A40[]`; the nearest
  engine hold `0x800A2BF4`; ranks, places and result halfwords at
  `0x80098C78`; camera distance and heading; and the commands written through
  the cursor `0x800A39CC`.
- Loop counters and working values live in fixed globals (`0x8009869C`,
  `0x800986D8`, `0x800986E8`, `0x800986F8`, `0x80098830` and the floats near
  `0x800CE788`). Called services can read or change them, so the replacement
  stores and reloads each one where the original does.

The original made 52 references to relocated race tables. The guest source
reads the [expanded tables](race-fields.md) directly.

## Task ordering and concurrency

All of this runs on the game thread, inside one graphics-task producer frame.
The task slot is chosen by s16 `0x8008C184`: base `0x800BF240` plus `0x7A50`
for the second slot. The function writes the slot and moves the cursor. It does
not send a message, wait, or publish the task. The caller does that later.

These parts depend on other threads or on work that is still queued. The
oracle runs synchronously and does not test them:

- Reuse of a task slot while the renderer still reads it. The original
  scheduler's completion messages own that rule.
- State 7 replacing asset memory that a queued task still uses. The host wait
  at `0x80001CD0` owns that rule; see [sky panorama](sky-panorama.md).
- Sound requests (`func_80066F84`, `func_800671F8`, `func_80067328`,
  `func_800673A0`, `func_800676B4`) hand work to the audio side. The oracle
  checks their order and arguments, not playback.
- Rumble requests reach the host motor through `func_8006A8B4`.
- The fade value `0x800A2D08` is advanced by another part of the game between
  calls. The oracle sets it from the test.

Scheduler and host timing policy stay outside this function.

## Host seams

The function used to carry 70 generated hooks and 52 instruction patches: 52
table relocations and 18 presentation or marker hooks. All are removed from the
generation inputs. The guest source reaches the host through three manual
calls. None receives a guest pointer.

### `lambo_flow_seam(request)`, `0x8F000058`

One `enum flow_seam` value from [guest/flow_seam.h](../guest/flow_seam.h) in
`a0`. The switch in [src/lambo_game_flow.cpp](../src/lambo_game_flow.cpp) maps
it to existing natives. An unknown value is ignored.

| Request | Former hook | Purpose |
|---|---|---|
| `TASK_BEGIN` | `0x80002560` | Diagnostic task start and [rain](rain.md) frame start. |
| `RACE_RESTART` | `0x800032B0` | Mark a pause-menu restart for the [race field](race-fields.md) setup. |
| `SPLIT_WIDE_BEGIN` | `0x800044DC` | Wide viewports for 3P/4P quadrants; see [HUD](HUD.md). |
| `SKY_BEGIN` | `0x80004DEC`, `0x80004E34`, `0x800052C0` | Tag the backdrop projection before it is loaded. |
| `SKY_END` | `0x80004EA4`, `0x80005308` | End the backdrop tag. |
| `CAMERA_OVERLAY` | `0x80005114`, `0x800053F4` | Draw camera rain after a viewport, and before the 2D layer. |
| `PANEL_BEGIN` | `0x800051D4` | Stretch the 3P map-panel background. |
| `PANEL_END` | `0x80005208` | End that stretch. Sent after every played frame; the host ignores an unmatched end. |

### `lambo_flow_fov(degrees)`, `0x8F00005C`

Takes the authored vertical field of view in `f12` and returns the value to use
in `f0`. It is asked once per projection. Replaces five register hooks.

### `lambo_flow_sky_visible(authored)`, `0x8F000060`

Takes the authored decision (fewer than three players) in `a0` and returns the
decision in `v0`. It is asked once per viewport. The spectator view always
draws the sky, as in the original.

## Verification

[The oracle builder](../tests/build_flow_reference.py) checks the ROM and body
digests and rebuilds the original body with N64Recomp. It applies the 52 table
relocations and a frozen copy of the 18 former hooks. It does not read the
production hook or patch lists.

[The parity harness](../tests/test_game_flow_parity.cpp) runs the compiled guest
and the oracle side by side over 6,953 matrix fixtures and 78 scripted
sequences. For every update it compares:

- the ordered calls to all 28 services and three seams, with their arguments;
- a digest of the shared state at each call, including the display-list cursor,
  so a late store or a moved command fails at the call that could observe it;
- the RAM ranges the function and its stand-in services write, including the
  command bytes. The rest of the test memory, except compiler-owned stack
  scratch, is compared after each group.

The seam requests run the production switch in `src/lambo_game_flow.cpp`. The
services and the natives behind the switch are deterministic stand-ins. They
change the shared scratch words, so a cached value is detected.

Coverage:

- Structured matrix: phases 0 to 6, modes 0 to 4, player counts 0 to 5, pause
  states 0 to 4 and three fade states. Circuit, direction, split layout, sky
  decision, field-of-view offset and field size vary across it.
- Every pause-menu cursor from 0 to 7 with each button pattern, player count
  and race mode.
- 3,000 random fixtures of three updates each.
- Sequences that also assert the documented outcome: attract timeout and START
  back to the title, countdown into driving, pause and continue, restart, leave
  and retire for one to four players in modes 0 to 3, split toggle, view
  adjustment, arcade round advance and end, single-race results, both
  championship outcomes, finish-display skip, and the phase 4 timer.
- A snapshot replay restores RAM and requires the next update to repeat exactly.

The harness fails if any service, request or query was never exercised. Fifteen
deliberate source mutations (dropped, moved and reordered requests, lost scratch
stores, wrong comparisons, limits and constants) were each detected during
development.

The zero fog range is checked on the guest only. The recompiled original faults
in the host's own division before it reaches the ROM's guard, so the oracle
cannot run that input. The guest must stop at the fog command after exactly the
calls the oracle makes for a valid range.

Limits: the services' own output, the rendered picture, sound playback and
thread timing are outside this fixture. Environment variants 0 and 2 are the
only ones this body selects.

~~~text
cmake --build build --target lambo_game_flow_parity_tests lambo_game_flow_seam_tests
ctest --test-dir build -R "lambo_game_flow" --output-on-failure
python -m unittest tests.test_game_flow_evidence
~~~

`lambo_game_flow_seams` checks the request switch and the registers of all three
calls. It needs no ROM.

### Runtime mods

`src/register_overlays.cpp` keeps the original entry `0x800024F8` in the
runtime's base function table with its size, so mods can hook the function and
an ordinary replacement reports a conflict. The
[guest-source smoke package](../tests/mods/guest_source/README.md) covers both.

This function is the first guest source that calls a service the port overrides
natively: the rumble request `func_8006A8B4`. The generator omits native
overrides from the base table. The runtime could then not resolve the call when
a mod hooked this function, and the whole mod load failed. The port now adds
that entry with size zero. A mod cannot hook it, and an ordinary replacement of
it is registered as a conflict.
`tests/test_guest_replacement_registration.py` checks that every service called
by guest source has an entry.

### Game runs

On 2026-12-21 a Windows/MinGW GCC 15.2 build with the USA ROM passed these runs.
Every input replay was verified to its last frame.

| Run | Covers |
|---|---|
| `harness-smoke` and temporary copies, headless | Warp into time trial, arcade, single race and championship; one to four players; circuits 1, 2 and 5. |
| `circuit-1` to `circuit-6` time-trial replays, headless | Longer drives on each circuit. Circuits 4 and 6 need `--timeout 200`; their replays are longer than the runner's 90-second default. |
| `tools/check_race_field.py --reverse 1`, headless | Reversed one-player races on circuits 3 and 5, a reversed championship race on circuit 1, and reversed two- and four-player races on circuits 2 and 1, each read back from a save state. |
| `tools/run_runtime_acceptance.py --headless` | Save-state restore, injected results, standings and the next championship round. |
| `repeated-reset`, `launcher-quit` and `menu-to-race-smoke`, rendered | Reset from a race and from the title, quitting, and the normal menu route into a race. |

Arcade races cannot be warped to a chosen circuit or direction. The original
loader clears the reverse flag for that mode and does not read the circuit
cursor.

Three rendered 16:9 races with one, two and three players were looked at once.
The sky reached both edges, the quadrants filled their quarters, and the
three-player map panel reached the right edge.

These runs do not compare pictures or timing with the original game. No race was
driven to a natural finish; the finish paths are covered by the oracle sequences
and by the injected championship results. No Android, Linux, Miyoo or physical
controller run was made for this change.

## Follow-on: menu setup `func_8003CD84`

Boundary assessed, migration deferred. This function fills the menu item tables
when a setup or results screen opens. Its four reverse-track gates belong to
the [cheats](cheats.md).

| Item | Evidence |
|---|---|
| Range | Runtime `0x8003C184..0x8003DA80`, size `0x18FC`. One `0x60`-byte frame and one return, at `0x8003DA78`. |
| Branches | 98 static branches, all inside. One 31-entry jump table at `0x8008E268`, all inside. |
| Callers | Seven direct calls, from `func_80038BD8`, `func_80038C88`, `func_80038CD4`, `func_80038D20`, `func_80038D6C` (now `guest/menu_screens.c`), the menu input handler (now `guest/menu_input.c`) and `func_8004DCC0`. |
| Callees | Four direct calls to `func_80011710`, `func_80013328` (twice) and `func_80054BCC`. |
| Overlap | `func_8003DD40` covers its last `0x940` bytes. That address has no direct caller, no stored pointer and no prologue. It is an old split inside this body and would be absorbed by a replacement. |
| Hooks to replace | Four reverse gates, the player-name seed at `0x8003CE68`, the bounded place lookup at `0x8003CFC0`, and 28 table relocations. |

The boundary is clean enough for a complete replacement. It is a separate
change for three reasons. It runs in menu and results states, not in the race
frame. Its call to `func_80011710` resets the pool that
[mod extensions](mod-api.md) depend on. Its oracle needs fixtures for 31
screens. Two small calls would replace the hooks: a reverse-access query and a
player-name seed. The four gates stay as generated hooks until then.

## Regions

This page describes the USA function. The Japanese generation input keeps its
original body. No Japanese behavior is claimed.
