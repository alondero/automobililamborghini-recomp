# Guest source runtime compatibility fixture

This developer-only package checks runtime hook regeneration for compiled guest
replacements. It calls both vehicle selectors, menu input and the empty-list
vehicle updater through their original symbols, requiring entry and return
hooks to execute once each. Synthetic guest fields are saved and restored around
the calls. Menu sensitivity 1.5 checks the guest helper and host double query.

The runner then warps into a race with partial analog throttle and brake,
requiring another updater entry/return, completed race/AI control and scene
builder entry/return hooks and both read-only probe outputs. This exercises
active updater helpers and host query/observer calls after runtime
regeneration. The race also needs two completed entry/return pairs on the 2D
dispatcher `func_80050860` and on the race frame `func_800030F8` that owns the
other race calls. The vehicle physics body `func_8001EC1C` must complete twelve
pairs without nesting, each entered with a valid vehicle index. Separate packages attempt ordinary replacements of
each of the 575 guest-source functions covered here and must be rejected as base-recomp
conflicts. The hook case also requires completed entry and return pairs on
all nine [race core](../../../docs/race-core-source.md) functions, after one race
setup. The race warp skips the menus, so a second run of the same package boots
normally and requires two completed pairs on the menu screens `func_80038D6C`.
The race also needs every other recovered function: no
entry without its return, and twenty [race helpers](../../../docs/race-helpers-source.md) reached by the third 2D
layer. The five endless threads must be entered once and never return. A failure names the hook index. At
that point one game update `func_800028D0` must be open and the earlier ones
completed, and the main thread `BootLoadInitialAssets` must have been entered once.
Packages are built and run a few at a time, each in its own profile.

Build with the same Zig and pinned RecompModTool used by the port, then run
against the newly built executable:

~~~text
python scripts/build_guest_source_smoke.py --zig path/to/zig --mod-tool path/to/RecompModTool
python tools/check_guest_source_mods.py --exe build/lamborghini_modern.exe --rom "Automobili Lamborghini (USA).z64"
~~~

Packages and logs stay under `build/guest-source-smoke` and
`build/guest-source-mod-check`. The runner stages a temporary isolated profile,
rejects portable-marked executables, and never installs these packages in a real
player profile. Runtime checks complement the ROM parity tests; they do not
establish interactive menu feel, visual correctness or Android behavior.

## Recorded result

On 2026-11-07, the original five cases (the hook fixture and four replacement
cases) passed against the rebuilt Windows/MinGW GCC 15.2 port using the USA ROM
documented in the source-patch pages. Packages were built with Zig 0.13.0 and
the pinned RecompModTool. The hook case logged one successful synthetic
original-call/entry-return/helper check, then a successful active-race updater
hook check. Throttle and brake observer output confirmed analog samples 32768
and 16384, with the brake ramp reaching 4.0. The run reached 600 VIs, 272 swaps
and race state 8, then exited normally.

Each ordinary replacement was rejected before the game thread started, naming
the expected USA entry: `0x8003E80C`, `0x8003E96C`, `0x80041BD4` and
`0x80019120`. Logs are generated locally under `build/guest-source-mod-check`.
The isolated temporary profiles were removed and no game process remained.

On 2026-12-21, all seven cases passed against a rebuilt Windows/MinGW GCC 15.2
port with the same ROM, Zig 0.13.0 and the pinned RecompModTool. The hook case
now also requires completed race/AI control (`0x8002C77C`) and scene builder
(`0x80009AC0`) entry/return pairs before it reports the active-race check; the
race draws its first scene after its first update, so the report is made by
whichever return hook completes the set. The two added replacement packages
were rejected as base-recomp conflicts naming those entries. Before this run
neither entry was in the base function table, so the loader reported that the
function did not exist; `tests/test_guest_replacement_registration.py` now ties
that table to the replacement registry.

On 2026-12-22, all 16 cases passed against a Linux (GCC) build with the same ROM
and tool versions. The hook case also required the race core pairs, and the five
added replacement packages were rejected as base-recomp conflicts. Later that day
the set grew to 22 cases with the object spawner, vehicle movement, pace control,
waypoint progress and menu screens, and the added menu run. All 22 passed.

The fixture also requires two completed 2D dispatcher entry/return pairs at
USA `0x8004FC60` during the race and builds an ordinary-replacement conflict
package for `func_80050860`. On 2026-12-21, before the scene builder cases
were combined with it, that set of seven cases passed against a rebuilt
Windows/MinGW GCC 15.2 port: the hook case logged the synthetic check, the
dispatcher pairs and the race updater pair, reached 600 VIs, 274 swaps and
race state 8, and exited normally.

Later on 2026-12-21 the set grew to nine cases with `func_800030F8` at USA
`0x800024F8`. The first run of the hook case failed: the hooked race frame calls
the native rumble request `func_8006A8B4`, which had no base-table entry, so the
runtime could not regenerate the body. With that entry registered all nine cases
passed. The hook case reached 600 VIs, 251 swaps and race state 8, and exited
normally.

On 2026-12-21 the set grew to ten cases with `func_8001EC1C` at USA
`0x8001E01C`. All ten passed against a Linux GCC build from `build.sh` with the
same ROM, Zig 0.13.0 and the pinned RecompModTool. The replacement package was
rejected as a base-recomp conflict naming that entry.

On 2026-12-23 the set grew to 577 cases with all recovered USA functions. The
first run failed the hook cases: the runtime's table of host calls in
`src/lambo_guest_patches.cpp` lacked the fifteen new library calls, so no function
that uses them could be regenerated. `tests/test_recovered_evidence.py` now
compares that table with `guest/symbols.ld`. With the table complete all 577 cases
passed against a Linux GCC build, and the menu traversal below passed too.

## Normal menu traversal

Build the separate read-only observer and run the no-warp replay:

```text
python scripts/build_guest_source_smoke.py --menu-walk-only --zig build/toolchain/zig-windows-x86_64-0.13.0/zig.exe --mod-tool ../../build/lib/N64ModernRuntime/librecomp/N64Recomp/RecompModTool.exe
python tools/check_guest_menu_walk.py --exe build/lamborghini_modern.exe
```

The checker stages the observer in a fresh artifact-local profile. The scenario
and recording are `scenarios/guest-menu-walk.json` and
`recordings/guest-menu-walk.jsonl`. Run this scenario through the checker: its
log expectations require the observer package. Neither warp nor state loading
is allowed. The observer has no init callback or synthetic calls, and only reads
game state at actual original-symbol entry/return hooks. Its halfword addresses
are the USA bindings verified in [vehicle selectors](../../../docs/guest-vehicle-select.md)
and [menu input](../../../docs/menu-input.md). It compiles as big-endian guest
MIPS, so ordinary halfword loads use guest byte order, not host RDRAM indexing.

The replay extends the existing menu-to-race recording at dispatch frame 290.
It moves from the car confirmation item onto the right arrow, presses A, moves
through the center onto the left arrow, presses A, returns to the center and
resumes confirmation. Each press lasts six dispatches and each release thirty.
The USA ROM item records at offsets `0x14A000`, `0x14A020`, `0x14A040` verify
center/right/left navigation and the arrow callbacks; selecting an arrow alone
does not activate a vehicle change.

On 2026-11-07 the rebuilt Windows executable passed: normal menu screens
`1 -> 2 -> 11 -> 13 -> 21 -> 31`, menu-handler return on car screen 13, right
selector `00 -> 01`, left selector `01 -> 00`, then race state 8 at VI 1779.
All 1488 replay frames were guest-verified; the run ended normally after 3425 VIs
and 1690 swaps. Both warp and state-load requested/applied flags were false.
Evidence is under `build/menu-walk/guest-menu-walk-x3_6s6m7` (stderr, managed
environment, replay, native and runner results). No game process remained.
`python -m unittest tests.test_game_scenario` also passed all 16 tests.
This is scripted headless dispatch evidence, not a visual or physical-controller
acceptance test.
