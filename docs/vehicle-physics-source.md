# USA vehicle physics source replacement

Status: **Implemented** USA guest C with 8,856 deterministic ROM-oracle
updates. This replaces the complete function declared as `func_8001EC1C`: the
suspension, tire, drive and movement update of one vehicle. It is behavioral
source, not a byte-matched build of the original source, and it does not change
the physics.

## Boundary and evidence

[guest/vehicle_physics.c](../guest/vehicle_physics.c) reconstructs
`func_8001EC1C`, runtime `0x8001E01C..0x80024AC0`, ROM `0x1EC1C..0x256C0`
(6,825 instructions, `0x6AA4` bytes). The body SHA-256 is
`2c0a9c713bd5092b68fe29bfad6274f3b1f3fe80aa6e37b4345187ba84d7eb64` on the USA
ROM with SHA-256
`CAB2467684A58BC19C787423D704A961AA497629763367D9FE691172DE58591C`.

Stage 0 findings. [tests/test_vehicle_physics_evidence.py](../tests/test_vehicle_physics_evidence.py)
checks the hashes, frame, escapes, caller and callees;
[tests/test_boundary_analysis.py](../tests/test_boundary_analysis.py) checks
the absorbed split pieces.

| Item | Evidence |
|---|---|
| Frame | One `0x38`-byte frame. Only `ra` is saved, at `0x34`. One matching epilogue and one return, at `0x80024AB8`. |
| Stack use | Outgoing arguments at `0x10..0x28`, the vehicle index at `0x3A` (the caller's argument slot). All other locals are fixed globals. |
| Incoming edges | One direct call, at `0x80026B00` in `func_8002622C`. No static branch enters the body from outside it. |
| Branch structure | 178 static branches to 107 distinct targets, all inside the body. No interior prologue, tail-call-shaped edge, jump table or escape. |
| Entry pointers | No stored or materialized pointer to the entry. Ten isolated ROM words outside the code hold a value inside the range; none is table-like. They are treated as asset bytes. |
| Outgoing calls | 35 direct calls to 7 functions. No indirect call. |
| Older split pieces | `func_80024C34` and `func_8002562C` are absorbed by the generator's split-merge record. They have no symbol of their own. |

A static scan does not establish indirect callers. The replacement keeps the
original entry for indirect callers and runtime mod hooks.

The source was written by hand from the instruction listing. No decompiler
output was used.

## Update order

`func_8002622C` calls the body on the game thread with one s16 vehicle index.
One call does this:

1. Distribute load over the four wheels from the ground normal and the previous
   velocity change.
2. Move each suspension and clamp it at its stops. A hard bump requests rumble.
3. Split velocity into a part along the ground and a part along its normal.
   Apply drag to the first, or stop it below a small speed.
4. Resolve front wheels 0 and 1: steering, self-steer, braking, side slip.
5. Resolve rear wheels 2 and 3: drive, wheel spin, engine limit, braking, side
   slip.
6. Average the wheels into a yaw step, then into the new velocity and speed.
7. For channels 1 to 4 only, call `func_80025834`.

A wheel counts as grounded from bit `4 + wheel` of the contact flags. An
airborne wheel keeps its velocity; a front one slows by 40 rate units and a rear
one revs with the engine. A grounded tire removes at most `grip` of its side
slip. The share that remains decides wear, marks, smoke, sound and rumble.

## Guest data contract

[guest/vehicle_physics.h](../guest/vehicle_physics.h) declares the records with
size and offset assertions. All accesses compile for the big-endian MIPS guest
and are never cast over host RDRAM. A `field_XX` name has a recovered width and
offset only.

| Record | Base and stride | Fields used |
|---|---|---|
| Vehicle | `0x80910000`, `0x10C` | s16 channel `+0x0E`, u16 category `+0x12`, position floats `+0x14`, normal `+0x20..+0x28`, facing pair `+0x40/+0x44`, yaw step `+0x64/+0x68`, velocity `+0x6C..+0x74`, scaled change `+0x78..+0x80`, u16 contact flags `+0x84`, s16 wheel surface `+0x86[4]`, s32 speed `+0x90`, engine values `+0x94..+0x9E`, brake demand float `+0xA0`, s16 gear `+0xA8`, throttle `+0xAA`, brake latch `+0xAC`, `+0xAE`, steering `+0xB2`, wheel rate `+0xC8[4]`, tire grip float `+0xD0[4]`, s16 suspension travel `+0xE8[4]`, wheel load `+0xF0[4]`, suspension rate float `+0xF8[4]`. |
| Racer | `0x80902000`, `0x84` | s16 status `+0x02`, floats `+0x48/+0x4C`, s16 `+0x52`, warning delay `+0x54`, `+0x56`, spin surface `+0x64[2]`, spin amount float `+0x68[2]`, slide surface s16 `+0x70[4]`. |
| Working wheel | `0x80098478`, `0x2C` | Offset, unit offset, side direction and the two speeds. Rewritten for every vehicle. |
| Engine row | `0x8013E0F0`, `0x34` | Upper speed s16 `+0x04`, final ratio `+0x0C`, gear ratios `+0x10`. See [car differences](CAR_DIFFERENCES.md). |
| Tire smoke | `0x800A4860`, `0x780` per channel, `0x40` per slot | Surface s16 `+0x00`, drift s32 `+0x28..+0x30`. |

Inputs also read: player count s16 `0x800CE6A4`, current channel s16
`0x800CE6AA`, difficulty s16 `0x800CE79C` and the pit-stop setting s16
`0x800CE7B0`, which also enables tire wear. Tuning tables and float constants
keep their USA ROM addresses. The header lists each value in a comment and the
evidence test compares it with the ROM.

Outputs beyond the two records: smoke records, tire sound states s16
`0x800BF0C0[16]`, rumble words s32 `0x800A3A30[4]` and `0x800A3A40[4]`, and the
worn-tire notice s16 `0x800986AE[]/0x800986BE[]`.

The original keeps its loop counters and working values in fixed globals.
Called services can read or change them, so the replacement stores and reloads
each one where a service could observe it. The body keeps no other state; guest
RAM is enough to replay an update.

### Original behavior kept on purpose

- The bump-stop rumble writes the channel less one into `0x80098830`, which
  holds the contact flags for the suspension loop. The remaining wheels of that
  update then use the airborne spring values.
- The braked rate of a front wheel is not subtracted from the stored rate. The
  rear one is.
- Vertical velocity is computed but not written back to the vehicle.
- The tire sound slot is signed. A channel below 1 would reach before the table.
  Race channels start at 1.

## Port features in this function

The original behavior needs no host call. The body reports slip to the read-only
[telemetry](physics-telemetry.md), and can run as one of several steps in an
update; see [physics rate](physics-rate.md). Its only generated hooks were the 174 references to
relocated race tables, and the source reads the [expanded tables](race-fields.md)
directly. The hooks and their instruction patches are removed from the
generation inputs.

- [Analog brake](analog-brake.md): the vehicle updater stores demand and latch
  in the vehicle record. This body reads them: demand times 10 is the rate lost
  per update, and demand 16 below rate 2000 locks the wheel. The latch must be
  positive as a signed halfword.
- [Rumble](rumble-triggers.md): a bump stop raises the player's intensity to 50
  and adds 5 to the hold word. A hard slide stores 28 and 20 when the intensity
  is below 32. The race frame forwards the words.
- [Slipstream](rivals.md): `drag_share()` takes up to 60% off the drag of a fast car that is
  less than 25 m behind another one. Off, the share is 1 and the result is the original's.
- [Game rate](native-tick-rate.md): a player's car has its steering angle from each tick.
- Tire wear follows the pit-stop setting and stops at a difficulty-dependent
  share of the new value: 0.75 for Novice and 0.45 for Expert.

## Verification

[The oracle builder](../tests/build_physics_reference.py) checks the ROM and
body digests and rebuilds the original body with N64Recomp and the 174 table
relocations. It does not read the production hook or patch lists.

[The parity harness](../tests/test_vehicle_physics_parity.cpp) runs the compiled
guest and the oracle side by side over 1,512 fixtures and 8,856 updates. After
every update it compares:

- all test RAM. The only exclusion is stack scratch at `0x7FE000..0x7FF020`,
  because the two compilers place temporaries differently and nothing reads the
  area after the return;
- the ordered calls to all seven services, with their arguments;
- a digest of the shared scratch and both records at each call, so a late or
  missing store fails at the call that could observe it.

Coverage:

- Channels 1 to 16, both difficulties, wear on and off, and all 16 combinations
  of grounded wheels, for three updates each.
- 480 sequences of 12 updates for channels 1 to 5 with one to four players.
- Eight parked cars in neutral with playing slide sounds.
- Brake demand 0, 0.5, 3, 8, 15 and 16 with zero, positive and negative
  latches; throttle 0 to 32767; steering on both sides of its limits.
- Suspension at and beyond both stops, every signed-halfword extreme of travel,
  speeds from rest to 400 and reverse, and drift up to sideways.
- A snapshot replay restores RAM and requires the next update to repeat exactly.

The harness counts named outcomes, such as both rumble writes, each sound start
and stop, wear, the tire floor and throttle lift, and fails if one never occurs.

Limits of the comparison:

- A branch-coverage run of the oracle found two directions that no fixture
  takes: a self-steered wheel vector of exactly zero length, and a resting front
  wheel with a leftover working value of at least 0.955. Working through the
  arithmetic suggests neither can happen.
- Deliberate source mutations were run during development. Of 140 sampled
  mutations, 130 were detected. The other ten swap a strict and a non-strict
  comparison, which differ only when both values are exactly equal. All 67
  ordering comparisons were then mutated this way; 43 were not detected. Their
  strictness, order and constants were checked against the original compare
  instructions by reading.
- No fixture uses a NaN input.
- The services are deterministic stand-ins. Their own output, sound playback,
  thread timing and driving feel are outside this fixture.

~~~text
cmake --build build --target lambo_vehicle_physics_parity_tests
ctest --test-dir build -R lambo_vehicle_physics_parity --output-on-failure
python -m unittest tests.test_vehicle_physics_evidence
~~~

### Runtime mods

`src/register_overlays.cpp` keeps the original entry `0x8001E01C` in the
runtime's base function table with its size, so mods can hook the function and
an ordinary replacement reports a conflict. The
[guest-source smoke package](../tests/mods/guest_source/README.md) covers both.

### Game runs

On 2026-12-21 a Linux build (GCC, `build.sh`) with the USA ROM passed these
headless runs:

| Run | Covers |
|---|---|
| `harness-smoke` | A driven time trial on circuit 1; every replay frame verified. |
| `tools/run_runtime_acceptance.py --headless` | Moving fields of 2, 6 and 16 cars, and championship results into round two. |
| `tools/check_guest_source_mods.py` | All ten cases, including the entry and return hooks and the replacement conflict for this function. |

The oracle's services are stand-ins, so one further comparison used the real
ones. A temporary executable was linked with the recompiled original body in
place of the guest source. Both executables drove the same five replays with the
vehicle trace on: a time trial and an arcade race on circuit 1, a time trial on
circuit 2, a single race on circuit 5, and a two-player championship race. All
12,030 traced vehicle records, up to six cars per frame, were identical in every
byte. The trace covers vehicle records, not sound, smoke or rumble.

No race was driven to a natural finish. No rendered, Windows, Android, Miyoo or
physical controller run was made for this change.

## Regions

This page describes the USA function. The Japanese generation input keeps its
original body. No Japanese behavior is claimed.
