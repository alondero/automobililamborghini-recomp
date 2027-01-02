# Vehicle updater source replacement

Status: guest C implementation with 2,304 deterministic ROM-oracle parity cases.
This replaces the complete USA linked-object updater, not only the pedal blocks.

## Evidence and ownership

[guest/vehicle_update.c](../guest/vehicle_update.c) reconstructs
`func_80019D20`, runtime `0x80019120..0x8001E01C`, ROM
`0x19D20..0x1EC1C` (5,055 instructions). The complete body SHA-256 is
`03213bd6766ae072f5c6ef0e0797c552f5a1573ccc617fb0b1df4a089c4aad11`.
The USA ROM identity is
`CAB2467684A58BC19C787423D704A961AA497629763367D9FE691172DE58591C`.

The older disassembly splits this body at ROM `0x1E01C`; that fragment is not
a callable function. Both fragments' instruction words were compared with the
ROM, including the final return at runtime `0x8001E014`. The initial 15-entry
jump table was read from ROM data at runtime `0x8008D990`. A static control-flow
scan found two external direct calls, at `0x800025E0` and `0x800025EC`, both to
the function entry. Indirect callers are not established by that scan.
M2C assisted control-flow recovery; its unresolved type and byte-offset
expressions were replaced with explicit guest layouts. Tool output alone is
not proof of behavior. The independent ROM oracle is the behavioral check.

The function runs synchronously on the game thread. Its argument is the first
signed-halfword object index; `-1` is the empty-list sentinel. Each object links
to the next through +`0x06`. Human channels 1..4, AI channels 5..12 and authored
scenery channels 13/14 share this owner. Expanded racer records with flag bit
`0x08` and channel >=13 retain the port's AI dispatch substitution. It preserves
the original entry for indirect calls and runtime mod-hook regeneration.

[The guest layout header](../guest/vehicle_update.h) binds the existing relocated
vehicle, racer, camera and scenery tables. Vehicles have stride `0x10C` at
`0x80910000`; racers have stride `0x84` at `0x80902000`. These are big-endian MIPS
layouts, never host views of word-swapped RDRAM. Unknown fields retain offset
names. Signed loads, narrowing stores and the original float/double evaluation
steps are compatibility details, not opportunities to simplify arithmetic.

## Input and diagnostics

The host publishes controller input and steering settings. Guest code owns
throttle demand, brake demand/latch, steering work and accumulator updates.
`lambo_vehicle_input(port, kind)` returns a value, never a game pointer:

| Kind | Snapshot |
| --- | --- |
| 0, throttle | Bit 31 selects analog input, bit 30 requests diagnostics, low 16 bits are normalized demand 0..65535. |
| 1, brake | The same packed representation for brake demand. |
| 2, steering | Low byte is deadzone 0..20, bit 8 selects direct response, bit 9 enables the host input transformation query. |
| 3, steering input | Bits 8-15 pass the signed raw stick byte, bit 16 marks direct mode, and bit 17 marks the one query per steering update that may advance smoothing. The host returns the shaped/smoothed signed stick value. |

The throttle query remains at both the pre-digital capture and common merge,
preserving the existing sampling points. The [brakes](#brakes)
read one sample per update. Throttle retains the ten-unit ramp and A/Z fallback. Player-one
steering retains the scheme-2 exclusion and the centered-stick special case,
including a configured deadzone of zero.

At a higher [game rate](native-tick-rate.md) a player's throttle, brake and steering are read
at every tick, and each ramp takes its share of a step. The shares add up to the original's
step.

`lambo_vehicle_observe(kind, authored, snapshot)` records diagnostics for kinds
0..2. Kind 3 publishes optional [slide feedback](slip-rumble.md) after the human
branch returns from the [engine update](engine-update-source.md) `func_8002622C`; it does not modify the CPU context.
The host observer reads guest state on the game thread and writes no game RAM.
For steering, the pre-override work value and the settings snapshot are passed
explicitly so the existing CSV's authored/demand distinction is preserved.

## Brakes

The brake pedal uses the same guest functions as the brake button.
`func_80029DCC` brightens the brake lamp and advances the latch at vehicle
offset +0xAC. `func_8002A070` fades the lamp, frees it, then clears the latch and
the demand. The low 15 bits of the latch therefore mean both "the car is braking"
and "a lamp part exists", so nothing else may write them.

`brake_with_pedal()` runs only where the ROM would release the brakes: no brake
button is down, and the car is not out of time. A pedal at rest, or no
analog pedal, takes the ROM's release path. A pressed pedal takes the press path,
then sets the demand at +0xA0. The demand rises by one unit per update to the pedal's
target and drops to it at once. It carries on from the button's demand, so a
change from one control to the other does not let go of the brakes.

All of this is ROM state, so a game snapshot covers it. The ten port words at
`0x80901450..0x80901478` belong to the [physics rate](physics-rate.md). The first
four are zero between car updates; the others hold what one step leaves for the
next.

## Verification boundary

[The oracle builder](../tests/build_vehicle_reference.py) recompiles the full
ROM body independently with frozen old throttle and steering helpers and the existing race
relocations. [The parity harness](../tests/test_vehicle_update_parity.cpp)
compares persistent RAM and ordered external calls, except compiler stack scratch.
Its brakes are the buttons, as in the ROM. `lambo_brake_lamp` covers the pedal with
the ROM's own lamp code: lamp on and off, repeated presses, a change of control, pedal
force and a car that is out of time. Service stubs cannot prove
full downstream physics or presentation behavior ([vehicle physics](vehicle-physics-source.md)
has its own oracle), so the full build, driving
smoke, mod-hook compatibility and interactive checks must be reported separately.

The parity matrix passed 2,304 updates: 16 channels, 48 variants and three
successive updates, using one or three linked records. Cases include schemes
0..2, difficulty, button combinations, analog modes, deadzones 0/4/10/20,
negative speeds, throttle limits -1/0/10/100/32767, AI service states 0..3 and
racer status 0..2. A separate source-only snapshot replay
restores guest RAM after an update, then verifies the same
input reproduces the same updated RAM and ordered service calls.
The native publication tests now exercise the actual packed input interface;
they no longer test retired host functions that wrote guest state.

The historical [throttle](analog-throttle.md), [brake](analog-brake.md) and
[steering](steering.md) notes explain the measured behavior being preserved.
Their former instruction-hook addresses are provenance for the oracle, not the
production interface after this replacement.

Windows verification of this migration passed a full Release application build
(MinGW GCC 15.2, Zig 0.13), all ten focused CTests, and the normal driving
harness (`harness-smoke`: 1,368 VIs, 601 swaps, state 8, 600/600 replay frames).
All five runtime mod checks passed: original-symbol calls and entry/return
hooks, active-race input queries/observers, and four expected ordinary-replacement
conflicts. This is automated runtime evidence; no interactive visual or Android
validation was performed. Logs are local build artifacts, not checked-in evidence.

The full Python suite completed with 422 tests, OK (14 skipped). The branch
also passed the documentation checker and a strict whitespace check with
`core.whitespace=blank-at-eol,blank-at-eof,space-before-tab`; this explicit
setting avoids local Git configuration masking CI whitespace failures.
