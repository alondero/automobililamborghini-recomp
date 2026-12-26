# Architecture

This page records the stable shape of the current system and its intended
boundaries. It is not a roadmap. New work belongs in an issue and pull request
with a focused test or measurement.

## System shape

The current build is a static recompilation pipeline:

~~~text
USA ROM + symbol/config files
            |
            v
N64Recomp and RSPRecomp
            |
            v
generated RecompiledFuncs/ and src/aspMain.cpp
            |
            +--> hand-written port glue
            |        |
            |        +--> N64ModernRuntime / librecomp / ultramodern
            |        +--> RT64 presenter and renderer
            |        +--> RecompFrontend settings and input
            |
            v
desktop window, Android surface, input, audio, saves
~~~

Generated C is not a decompilation of the original source. It is generated from
the supplied ROM and the checked-in recompiler configuration. The port still
contains unnamed symbols, stubs, native hooks, and direct guest-memory access.

Guest source replacements include the [pit handler](automatic-pit-stops.md),
[vehicle selectors](guest-vehicle-select.md), [menu input](menu-input.md),
[menu item renderer](native-options-menu.md),
[vehicle update](vehicle-source.md), [race/AI control](race-ai-source.md),
the [scene builder](scene-builder-source.md), the
[2D dispatcher](hud-dispatch-source.md), the
[race frame state machine](game-flow-source.md),
[vehicle physics](vehicle-physics-source.md) and the
[race core](race-core-source.md): cameras, race setup, wall collision, engine,
track triggers, object spawner, vehicle movement, pace control and waypoint
progress. The rest of the game is guest source too: the [race helpers](race-helpers-source.md), the
[menu screens](menu-screens-source.md), the [menu code](menu-code-source.md), the
[pit scene](pit-scene-source.md), the [contact math](contact-math-source.md), the
[geometry and boot code](track-geometry-source.md), the [save code](save-code-source.md), the
[audio code](audio-code-source.md), the [device managers](device-code-source.md), the [math library](math-library-source.md) and the
[main loop and state dispatcher](game-states-source.md). The
[system library](system-library-source.md) has recovered source as well, but the port does
not link it. Generated ROM code carries no injected host call.
The [decompilation approach](decompilation.md)
defines their long-term measurement and preservation direction.
`guest/` C is compiled to MIPS by Clang/LLD and passed through N64Recomp.
The host exposes settings/input queries and read-only diagnostics; guest source
owns the game logic. Runtime
registration retains the original entry address and supplies compiled patch
bytes and relocations for mod hook regeneration.

## Ownership and boundaries

| Area | Current owner | Boundary that must remain clear |
| --- | --- | --- |
| ROM-derived game functions | N64Recomp output | Never edit generated output by hand. Change symbols, config, or guest source, then regenerate. |
| RSP audio output | RSPRecomp output plus the audio bridge | Keep guest task data and host audio state separate. |
| Game-specific behavior | src/ port code and source patches | A shortcut must name its invariant, failure mode, and replacement path. |
| Runtime and threads | lib/N64ModernRuntime after local patches | Do not silently change the pinned dependency. Record a patch and the comparison with upstream. |
| Rendering | RT64 after local patches, plus port display-list hooks | Keep generic renderer behavior in a reviewable local patch and game-specific projection and display-list policy in the port. |
| Settings and input UI | lib/RecompFrontend adapted by src/ui/ | There must be one owner for persistence and one event path. |
| Saves | Port-owned Controller Pak storage | The game thread produces Pak traffic; host storage publishes it without blocking the emulation thread. |
| Build and patch application | build.ps1, build.sh, and Android script | Manual commands are useful for diagnosis, but the scripts define the supported sequence. |

The game logic runs on a recompiled game thread. Rendering, audio, input, file
storage, and the frontend have host-side threads or queues. A host thread must
not assume that a guest pointer is a normal host pointer. Guest addresses are
offsets into the emulated RDRAM image and use N64 byte order.

## Generated and hand-written files

| Path | Status | Safe change |
| --- | --- | --- |
| RecompiledFuncs/ | Generated and ignored | Change ROM/config inputs. Do not edit. |
| src/aspMain.cpp | Generated and ignored | Change the RSP input or generation config. Do not edit. |
| lamborghini.syms.toml, lamborghini.us.toml | Checked-in generated configuration copies | Regenerate with scripts/gen_syms_toml.py when the source symbol data or replacement registry changes. Review the diff. |
| RecompiledFuncsJP/ | Generated and ignored; not linked yet | Change the Japanese inputs. Do not edit. |
| lamborghini.jp.syms.toml, lamborghini.jp.toml | Checked-in generated configuration for the [Japanese cartridge](japanese-rom.md) | Regenerate with scripts/gen_jp_syms_toml.py after a USA symbol, patch-list, or replacement-registry change. Review the diff. |
| dump.toml, scripts/n64recomp_race.toml | Hand-maintained generation inputs | Record evidence for every symbol, hook, split, stub, or ignored function. |
| decompilation.toml | Hand-maintained complete-replacement registry | Keep primary symbols, absorbed split fragments, evidence links, and verification status current; generation scripts and the progress report both read it. |
| guest/ | Hand-written guest C, layouts and linker symbols | Compile through cmake/GuestPatches.cmake; verify behavior against the ROM oracle. |
| build/guest/ | Generated and ignored | Rebuild from guest source. Do not edit. |
| src/ | Hand-written port and tests | Preserve guest layout, units, ownership, and thread assumptions. |
| patches/ | Hand-written dependency deltas | Apply through the build scripts. Do not edit a dependency checkout and forget to update the patch. |
| tests/, scenarios/, recordings/ | Hand-written evidence and regression fixtures | Keep fixtures small, deterministic, and documented. |

force_stub.txt is also part of the generation boundary. A forced stub can keep
the port running, but it is not proof that the original function is unneeded.
The list is empty now: every declared function has recovered source. The generator
still reads it, so that a bad range can be stubbed while it is investigated.

The USA symbol table describes one `.text` section, ROM `0x1000` to runtime
`0x80000400`, and the USA image has no code overlay. A forced stub that fails
to recompile is therefore not a mapping failure: its branch targets are already
inside that one section.

Every line of `force_stub.txt` is `name disposition reason`. `pending` means the
declared size is too small, and the reason names the lowest target the function
branches to outside its own range, the declared symbol that covers it, and how many
further targets there are; `overlap` means no static branch leaves the range, but the
whole range sits inside a symbol that is emitted for real, so emitting this body would
duplicate code.
`tests/test_force_stub.py` checks the format, keeps the file reconciled with the
symbol table, and recomputes every recorded reason from the ROM. Its scanner
decodes every static branch form the VR4300 has, including the branch-likely
(`beql`/`bnel`/`blezl`/`bgtzl`) and COP1 (`bc1f`/`bc1t`/`bc1fl`/`bc1tl`) forms;
a scanner without them reports no target for a function that has one, so the
test pins each form.

Measured on 2026-12-20, the file holds four entries after the Stage 0 boundary
passes removed 72 lines. Three are `pending` and one is `overlap`. Together the
pending entries reach three distinct out-of-range targets, and every one lands
inside another declared symbol. The cause is still a declared size that is too
small; the split-merge corrections in `scripts/gen_syms_toml.py` are the place
to fix an ordinary function.

The three pending entries are not ordinary gameplay splits. They sit in the
coprocessor-zero interrupt and thread-dispatch region. `func_8007D874` and
`func_8007D890` are a local queue helper and its continuation embedded across
the `func_8007D520`/`func_8007D660` dispatcher declarations; even joining those
two pieces still leaves a branch back to runtime `0x8007CC44`.
`func_8007D95C` is an externally called context-save and scheduler entry using
coprocessor-zero state, 64-bit context saves, and a nonstandard control-flow
shape. `tests/test_boundary_analysis.py` recomputes those facts. No standalone
boundary correction for this region has been proven that can be represented as
an ordinary emitted function.

The Japanese table is different. It describes two sections, `.text` and
`.ovl_801F9800`, because that cartridge copies a code overlay to a runtime
address the linear rule does not predict. The generation pipeline already
supports that shape; see [Japanese cartridge](japanese-rom.md).

## Guest memory is transitional infrastructure

Port-side code currently reads and writes guest memory for input bridges,
warps, interpolation, VI state, save states, track corrections, and some
renderer workarounds. These writes are fragile because they depend on fixed
addresses, layout offsets, timing, and the current generated code.

Treat each such access as a constrained bridge:

1. State the address, width, byte order, units, and owning game phase.
2. State which thread may access it and what makes the access safe.
3. Add a focused test or capture when a deterministic check is possible.
4. Link the evidence or investigation that established the layout.
5. Name the source-level replacement that would remove the bridge.

For example, the vehicle schema in src/lambo_vehicle.h is a packed guest
layout, not a host object. The save-state tool snapshots guest RAM at a frame
boundary, but it does not serialize native thread stacks or renderer/audio
state. It is a developer diagnostic, not a general quick-save promise.

The desired path is better decompilation and source-level patches, followed by
stable symbols and explicit hook contracts. A future code-mod API should expose
versioned functions and data owned by the game or a documented mod layer. It
should not require arbitrary mods to write raw addresses. No such complete API
exists today. The [experimental package loader](modding.md) provides
stock-function hooks, package configuration, and a versioned logging export.
The [experimental v1 game interface](mod-api.md) adds named data queries,
lifecycle events and racer extensions, with USA-specific layout limits.
The [gameplay extension design](gameplay-extension-seams.md) proposes capability
discovery and regional availability rules without replacing those interfaces.

The [guest-source candidate audit](guest-source-candidates.md) records the
pre-migration ranking and bridge inventory that led to these replacements.
Host lifecycle work and mechanical relocations remain separate from guest-owned
behavior reconstruction. The vehicle updater's per-port brake ramp lives at
`0x80901440..0x80901450`, inside the existing race snapshot region. The ten
[physics rate](physics-rate.md) words follow at `0x80901450..0x80901478`. The
first four are zero outside the engine update; input
publication and diagnostic counters stay on the host.

## Runtime, threads, and failure behavior

- The game thread consumes the final controller state and runs recompiled game
  functions.
- The input/frontend path receives host events and publishes controller
  profiles. Player one has an automatic preferred-controller/keyboard fallback;
  players two through four need assignment.
- The graphics thread consumes display-list work through the runtime and RT64.
  LAMBO_HEADLESS=1 selects the headless path used by scripted scenarios.
- The main-thread pump and the presentation thread's UI draw share the frontend
  mutex. The pump holds it only to dispatch events, reconcile the window, and
  sample input and rumble, because settings callbacks change that state during a
  draw. Audio device work, `SDL_PollEvent` and the driver advisory box run
  without it. [src/lambo_frame_pump.h](../src/lambo_frame_pump.h) owns these
  scopes.
- Audio tasks are translated and sent to a host sink. Audio device recovery is
  tested, but device and driver behavior remains platform-specific. The audio
  callbacks never wait for a device open or close, and resampling does not block
  the pump or the queue-depth query. The lock order is documented in
  [src/lambo_audio.cpp](../src/lambo_audio.cpp).
- The host save path owns files. A write must not block the game thread. A save
  failure must be logged and leave the in-memory state explicit.
- A crash or missing dependency is a build/runtime failure to diagnose, not a
  reason to claim that a feature works.

The runtime patches include scheduler dispatch, save-state thread relinking,
lazy RDRAM commitment, host configuration storage, frontend integration, and
game presentation. Their exact scope is listed in the patch inventory.

## Renderer boundary

RT64 provides the general N64 renderer, texture hashing/replacement, and the
normal F3DEX/extended-GBI path. This project adds local patches and game-specific
display-list or projection policy. The distinction matters:

- ordinary texture packs and standard display-list translation belong to the
  RT64 capability set;
- src/stub_renderer.cpp is a separate project-owned software renderer used for
  headless diagnostics and fallback behavior. It is not an RT64 feature or an
  upstream RT64 fork, and its own measurements need their own tests;
- Lamborghini-specific widescreen origins, backdrop tags, FOV matching,
  split-screen policy, and the Intel selection workaround are project-specific
  until an upstream maintainer accepts a general form;
- Windows MinGW and Android build fixes may be useful upstream, but they are
  platform patches until reviewed against the pinned upstream source.

See [the patch inventory](../patches/README.md) for the patch-by-patch status.
There is no private RT64 fork in this checkout. Some local patches still mix
generic-looking behavior with Lamborghini-specific policy; do not describe a
local patch as an RT64 feature without checking the pinned source.

## Patches and upstreaming

The build scripts apply patches to pinned public submodules. A patch is not
automatically an upstream contribution. To record a local delta, a human
maintainer must:

1. reduce it to a generic problem and a small reproducer;
2. compare it with current upstream code, not only the pinned checkout;
3. decide whether the behavior is reusable outside this game;
4. add tests or a capture that proves the behavior locally;
5. record the comparison, the purpose, and the limitation in
   [patches/README.md](../patches/README.md) and the pull request.

The record stays local. This project does not open issues on the upstream
projects it patches: their maintainers have said they do not want proposals
raised from this repository.

If a change is only needed for Lamborghini's game data, keep it in the port
and explain why.

## Evidence flow

Evidence should move through this chain:

~~~text
measurement or source observation
        -> issue or pull request while the work is active
        -> named invariant or hypothesis
        -> source/config patch or hook
        -> focused regression test or capture
        -> stable subsystem documentation
~~~

If a step is missing, label the claim as incomplete. Once the work is settled,
the lasting rule belongs in the relevant source, test, or subsystem page.
