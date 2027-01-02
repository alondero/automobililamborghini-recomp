# USA race/AI control source replacement

Status: **Implemented** USA guest C with 4,989 deterministic ROM-oracle
updates. This replaces the complete race/AI body declared as `func_8002D37C`.
It is behavioral source, not a byte-matched build of the original source.

## Boundary and evidence

[guest/race_ai.c](../guest/race_ai.c) reconstructs `func_8002D37C`, runtime
`0x8002C77C..0x80030D58`, ROM `0x2D37C..0x31958` (4,471 instructions,
`0x45DC` bytes). The body SHA-256 is
`19ac91a9c8736901a6a6e6623da8ce2019ef2f2c20b01886d1166c99db8a1594` on the USA
ROM with SHA-256
`CAB2467684A58BC19C787423D704A961AA497629763367D9FE691172DE58591C`.

The body starts with one `0x48`-byte frame and ends at one matching epilogue.
A static scan of symbol-covered ROM code finds five incoming direct calls, all
at the entry (`0x80019264`, `0x800194B4`, `0x8001CA38`, `0x8001CC10`, and
`0x8001DB8C`, inside the linked-object updater), and no static branch into the
body from outside it. There are no interior prologues, tail-call-shaped edges,
jump tables, stored entry pointers, materialized entry pointers, or escapes
outside the declared range. Indirect callers are not established by that scan.
The older split fragments `func_80030D98` and `func_80031850` are absorbed by
the generator's split-merge record rather than registered as functions. The
source replacement keeps the original entry for indirect callers and runtime
mod hooks. `tests/test_race_ai_evidence.py` checks the ROM hash, body bytes,
frame evidence, caller/callee inventory, and replacement wiring.

M2C assisted the first control-flow recovery. The current source is a rewrite
of that body in named steps, over the records and globals that every guest
source shares. It keeps the original's order of float and double operations,
stores and service calls. The independent ROM oracle is the behavioral check;
[its last run](#verification) was on the body before the rewrite.

## Guest data contract

The racer, vehicle, route and waypoint records and the globals come from the
[shared guest headers](decompilation.md#shared-guest-headers).
[guest/race_ai.h](../guest/race_ai.h) adds the tuning tables and the five path
points. All accesses compile for the big-endian MIPS guest and are never cast
over host RDRAM. A `field_XX` name has a recovered offset and width only.
The consumed fields are documented below.

The body runs synchronously on the game thread. It reads the active channel
s16 at `0x800CE6AA`, the live vehicle index s16 at `0x80098398`, race field size
s16 at `0x800CE7AC`, difficulty s16 at `0x800CE79C`, circuit s16 at
`0x800CE794`, player count s16 at `0x800CE6A4`, mode s16 at `0x800CE6B4`, and
the direction selector s16 at `0x800CE7A8`. The linked-object updater already
calls this entry, so the replacement completes that guest source boundary.

The port's expanded race layouts are used directly:

- Racer records are at `0x80902000`, stride `0x84`, covering the active human
  or AI channel and the competitor loop through channel 16. Recovered offsets
  include range and waypoint selectors `+0x0C/+0x0E`, progress/state floats
  `+0x14/+0x18`, accumulator `+0x2E`, countdown `+0x30`, counters `+0x32/+0x34`,
  throttle limit `+0x44`, state `+0x50`, and event timer `+0x80`.
- Vehicle records are at `0x80910000`, stride `0x10C`. The body reads position
  `+0x14/+0x1C`, heading vector `+0x40/+0x44`, velocity terms `+0x6C/+0x74`,
  speed s32 `+0x90`, brake demand `+0xA0`, throttle s16 `+0xAA`, latch `+0xAC`,
  field `+0xAE`, channel s16 `+0x0E`, and steering demand `+0xB2`.
- The racer-to-body map is the expanded s16 table at `0x80901100`.
- Five `0x24`-byte path points at `0x800983C0` hold the waypoint, turn and
  direction of the track ahead: a waypoint number at `+0x00`, the turn from the
  first direction in degrees at `+0x10`, the same divided by 1, 2, 4 and 8 with
  distance at `+0x0C`, and a unit direction at `+0x14/+0x18`. The other bytes
  are unknown.
- Sixteen `0x10`-byte range records at `0x80121750` hold first/last waypoint and
  previous/next range halfwords at `+0/+2/+4/+6`, plus linked range selectors at
  `+8/+0xA` used by the distance-triggered scan. Waypoint coordinates and each
  point's `+0x08` scalar come through the native pointer at `0x800BF1C8`; point
  records also carry the documented `+0x0A` event code field.
- The remaining native globals are the shared scratch globals. The
  tuning tables and float/double constants keep their USA ROM addresses.

The relocation relationships required by the body are: racers
`0x800A5EE8 -> 0x80902000`, vehicles `0x800B69A8 -> 0x80910000`, and the
racer-to-body map `0x800CE818 -> 0x80901100`. Differences use the original
record strides, so expanded fields retain the stock per-record semantics.

## Host seam

The old generated maneuver-cap hooks are removed from the generation inputs,
along with the body's relocation instruction hooks; the guest source performs
the relocated accesses directly. The only host interface is
`lambo_ai_maneuver_cap_query()`, registered as manual guest call
`0x8F000014`. The guest samples it at the original comparison and cap-store
positions: once per entry to the `speed < 60` acceleration cap path, and a
second time only when the cap store is taken. The wrapper returns the value
from the existing `lambo_ai_maneuver_cap(rdram)` registration query through the
o32 result register; it accepts no guest pointer and provides no guest memory
access. With no registration, the value remains 100 and matches stock behavior.

Two more calls let rain change the driving. `lambo_ai_mistake_ticks()` gets the length of a
mistake and `lambo_ai_turn_speed()` the speed for a bend, both from the game's own tables,
and each returns the value to use. They return the same value on a dry road. See
[weather and time of day](weather.md).

With a driver pace of their own ([computer drivers](rivals.md)), the cars also choose a free
side to pass on, wait behind a car that leaves no room, steer into a slide and turn the wheel
twice as fast. `lambo_rival_option()` tells. On Original they drive as in the ROM.

The search for a car ahead ended in the ROM by setting its counter to 100. Its limit grows
with speed, so a car at thousands of km/h, such as one that lands from far above, could go
on past that. The source ends the search when it finds a car. Below such speeds both are the
same.

No host input sampling, package loading, file I/O, renderer policy, or mutable
host gameplay state is owned by this function. All throttle, brake, steering,
waypoint, counter, event-timer, and service-call ordering changes happen in
guest RAM through the existing guest bindings.

## Verification

The parity numbers below are for the body before the shared-record rewrite. The
rewrite was compared with that body, both compiled for MIPS, on generated RAM
states in an emulator with every service stubbed: persistent RAM, ordered calls
and arguments were equal. The ROM oracle has **not** been run on the rewrite,
because the machine that made it had no cartridge image. Run it before a
release.

[The oracle builder](../tests/build_race_ai_reference.py) checks the ROM and
body digests, rebuilds the complete original body independently with only the
race-table relocations, and adds frozen test hooks for the old cap comparisons.
It does not read the production hook or patch lists.

[The parity harness](../tests/test_race_ai_parity.cpp) compares the compiled
guest replacement with that oracle over 1,965 fixtures and 4,989 updates. It
compares persistent RAM and ordered service calls, including arguments and cap
query ordering, for the seven existing callees (`func_80029DCC`,
`func_8002A070`, `func_80037F5C`, `func_80066F84`, `func_80075720`,
`func_80075730`, `func_800758F0`). Only compiler-owned stack scratch at
`0x7FE000..0x7FF020` is excluded.

Coverage includes all human and AI channels 1..16 in native-six and expanded
16-entrant fields, both difficulties and directions, player counts 1..4, normal
and attract modes, boundary/mid/near/far waypoint variants, both linked and
unlinked range cases, racer status values 0..3, progress/countdown/event-timer
variants, signed-halfword throttle extremes, and caps 0, 60 and 100. A focused
sweep additionally covers every cap from 0 through 100 against throttle values
around zero, the old 100 cap, and both signed-halfword overflow edges. The
multi-update sequences compare every successive update, and a snapshot replay
restores RAM after a step and verifies identical state and ordered calls on the
next update.

The service calls are deterministic test stubs; their downstream physics and
audio behavior are outside this fixture. Run the focused parity test with:

~~~text
cmake --build build --target lambo_race_ai_parity_tests
ctest --test-dir build -R lambo_race_ai_parity --output-on-failure
~~~

Parser tests cover the source and generator wiring without a ROM. The
`lambo_guest_settings` fixture checks the manual cap-query o32 ABI, and the
guest-source smoke package includes an entry/return hook fixture for
`func_8002D37C` plus an ordinary-replacement conflict case. A Japanese body is
not installed or claimed by this USA change.
