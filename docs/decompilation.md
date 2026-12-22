# Decompilation approach

Status: **Active direction**. The long-term target is complete, preservation-quality
decompilation. The current replacements are complete behavioral reconstructions,
not byte-matching builds of the original source.

This page has two parts. The first is a project-neutral approach that other
static-recompilation ports can share. The second records how this repository
applies it. The current generated report is the
[decompilation progress map](decompilation-progress/index.html).

## Why decompile when static recompilation already runs?

Static recompilation answers an execution question: it translates original
machine code into native code. Decompilation answers an ownership question: it
recovers what the program means. The important product is not merely another
way to run the game. It is readable logic, named data, explicit invariants,
and behavior that can be changed safely.

The practical benefits are:

- fewer fixed addresses, register assumptions, stack offsets, and instruction
  hooks;
- safer gameplay, rendering, input, and content enhancements;
- stable mod seams that can be documented without exposing raw memory;
- better debugging because knowledge lives in types, names, tests, and invariants;
- deterministic comparison against the original program instead of repeated
  rediscovery;
- a cleaner preservation record for future ports, regional comparison, and
  research;
- eventually, the option to compile more of the game as ordinary native source
  rather than as machine-translated output.

These benefits arrive incrementally. A project does not need to wait for 100%
coverage before a migrated system becomes easier to maintain.

## What 100% means

Three different measurements must not be conflated:

1. **Coverage:** every original code body, data layout, and asset reference has
   a readable owner.
2. **Assurance:** the reconstruction is verified. Behavioral equivalence is a
   useful intermediate stage. Byte-identical preservation is the stronger final
   evidence for code where the original bytes and build process are known.
3. **Execution architecture:** the game may still run through a static
   recompilation pipeline even after a function is reconstructed. Moving to a
   natively compiled decompilation runtime is a separate migration.

A clean 100% target therefore means more than translating every function once.
It means a coherent source baseline, correct data ownership, a reproducible
preservation check, and a clear separation between retail behavior and port
enhancements. Enhancements should layer on top of that baseline rather than
being hidden inside it.

Data and assets are part of the complete preservation target, but the current
progress report measures declared code entries and code bytes first. A future
report revision should add data coverage only after data ownership is defined
well enough to measure honestly.

## Rules of the approach

1. **Migrate complete behavioral units.** Do not call a convenient block a
   function when the original boundary is unknown. Shared tails and alternate
   entries belong to the same analysis until their relationship is proven.
2. **Evidence precedes names.** Unknown fields remain unnamed. Generated C and
   machine-learning or decompiler output are leads, not proof.
3. **Use an independent oracle.** Compare persistent memory and ordered service
   calls against the original body. The oracle must not reuse the production
   reconstruction as its own evidence.
4. **Preserve original entry behavior.** Entry addresses, indirect callers,
   mod-hook regeneration, byte order, field widths, units, timing, and failure
   behavior remain compatibility requirements.
5. **Separate retail behavior from enhancements.** A behavior-preserving core
   comes first. Port settings and enhancements enter through explicit,
   documented seams.
6. **Keep host services outside gameplay.** Devices, files, windows, renderer
   backends, Android lifecycle, and frontend policy remain host-owned. Guest
   source owns game rules and game state.
7. **Treat regions as separate until proven.** A matching name or instruction
   sequence does not authorize installing one region's replacement at another
   region's address.
8. **Move settled knowledge into durable form.** The result belongs in source,
   tests, symbol data, and stable documentation rather than only in a pull
   request or investigation note.

## Stages

### Stage 0: inventory and boundaries

Build a trustworthy symbol table, correct split or merged functions, identify
alternate entries, and record static callers. Classify stubs, native runtime
replacements, overlaps, and unclassified bytes. This stage is not optional:
bad boundaries make later percentages meaningless.

### Stage 1: behavioral source ownership

Recover a complete unit in readable source. Preserve unknowns explicitly.
Compile it through the existing guest pipeline when that pipeline is still the
production runtime. Verify it against an independent original-body oracle and
run the normal port checks. Most current migrations are at this stage.

### Stage 2: system hardening

Connect recovered functions through recovered data structures rather than
isolated address bindings. Replace private host shortcuts with named guest or
mod capabilities. Retire hooks only when their complete owner is understood.
At this stage, a system becomes maintainable rather than merely translated.

### Stage 3: preservation hardening

Reconstruct original file, data, compiler, assembler, and link behavior well
enough for byte-identical output where that is achievable. Keep enhancements
outside the preservation baseline. A byte-matched body is stronger evidence
than a finite behavioral matrix because the comparison is exhaustive for that
body's bytes.

### Stage 4: native integration

Decide whether the executable still needs machine-translated runtime plumbing.
A complete decompilation can initially continue through that pipeline for
compatibility. Replacing emulated-memory and recompiled-register machinery
with native objects is a separate architectural migration and should not be
pretended to happen automatically at 100% source coverage.

## Measurement contract

The checked-in [decompilation registry](../decompilation.toml) is the source
of truth for complete source replacements. The generated report reads that
registry, the symbol table, and the recompilation configuration. It reports:

- **function entries:** complete source-owned entries divided by independent
  declared entries. A replacement can list non-independent split fragments in
  its `absorbs` field; those fragments are excluded from the denominator
  instead of being counted as remaining work;
- **code bytes:** ranges covered by complete source replacements divided by
  declared function ranges. Ranges are unioned within each code section and
  then summed, so overlays that reuse one runtime address remain distinct
  bodies;
- **byte-matched bytes:** the subset with byte-identical preservation evidence;
- **overlapping declarations:** bytes named by more than one entry, reported
  separately rather than counted twice in the headline percentage;
- **mixed-source bytes:** source coverage that also has a non-source
  declaration. These bytes remain visible instead of being silently treated as
  exclusive ownership;
- **unclassified bytes:** bytes inside a code section but outside every
  declared function range.

Function count and byte count answer different questions. A small menu handler
and a large physics updater each count as one function, but their byte impact
is very different. Alternate entries and shared tails can overlap, so summing
declared function sizes is not a valid total. Absorbed split fragments do not
compete with their complete replacement for display area. For genuinely
overlapping independent entries, the report's function-size map divides shared
bytes among the covering entries only for display; the headline byte percentage
uses union ranges.

A percentage is evidence about declared code only. It is not a claim that data,
assets, regional overlays, or native runtime integration are complete.

## Adding a replacement in this repository

1. Select a complete unit using maintenance impact, feature value, behavior
   risk, and oracle feasibility. The historical ranking is in
   [guest-source candidates](guest-source-candidates.md), and the remaining
   coupling is in the [bridge inventory](guest-bridge-inventory.md).
2. Prove its boundaries, incoming edges, outgoing calls, data references,
   widths, units, owner thread, game phase, and failure behavior against the
   supported ROM.
3. Add or update its `[[replacement]]` entry in
   [decompilation.toml](../decompilation.toml) with the source file,
   documentation, verification, and status. Use `behavioral` until a byte-matched
   preservation check exists; reserve `matching` for that stronger state. The
   runtime function table and the mod compatibility checks are generated from
   this list, and every `guest/*.c` file is compiled.
4. Implement the complete replacement in guest source. Keep host settings and
   diagnostics behind narrow value-returning queries.
5. Build an independent ROM oracle and compare persistent memory, ordered
   calls, and relevant timing or ordering behavior.
6. Run the focused test first, then the normal build and scenario checks when
   the change can affect them.
7. Regenerate and review the progress report:

~~~text
python tools/build_decompilation_progress.py
python tools/build_decompilation_progress.py --check
python -m unittest tests.test_decompilation_progress -v
~~~

The generated interface is checked in so a reader can inspect the current map
without Python, a ROM, or a build tree. It contains no ROM bytes.

## Applying the same interface to another static-recompilation project

Keep the interface contract stable even when project details differ:

- a versioned `decompilation.toml` registry at the project root;
- complete replacement entries with symbol, label, unit, status, source,
  evidence document, and verification summary;
- the same `behavioral` and `matching` status meanings;
- generation inputs that consume the registry rather than maintaining a second
  replacement list;
- a deterministic self-contained HTML report generated by the same tool;
- overlap-aware byte measurement and explicitly reported unclassified bytes;
- no hand-edited percentages.

The portable registry shape is deliberately small:

~~~toml
schema_version = 1

[project]
name = "Example port"
target = "Example game (USA), original platform"
method = "Behavior-first guest-source reconstruction"
symbols = "game.syms.toml"
recompile_config = "game.toml"
documentation = "docs/decompilation.md"

[report]
output = "docs/decompilation-progress/index.html"
title = "Example decompilation progress"

[[replacement]]
symbol = "func_80000100"
label = "Example system"
unit = "example-system"
status = "behavioral"
source = "guest/example.c"
documentation = "docs/example-source.md"
verification = "1,024 deterministic original-body oracle cases"
absorbs = ["func_80000200"]
~~~

`absorbs` and `notes` are optional. Every other replacement field is required
so the map links evidence rather than presenting an unsupported percentage.
The symbol input is TOML with one or more `[[section]]` tables containing
`name`, `rom`, `vram`, `size`, and a `functions` array of `name`, `vram`, and
`size`. The recompilation configuration uses `[patches]` with `stubs` and
`ignored` arrays. Those are measurement inputs, not a requirement that every
project use the same recompiler.

A project with multiple code sections can use the same report because section
ranges are read from its symbol table. Project-specific semantic grouping can
be added later, but must not be invented just to make the map look complete.

## Current Lamborghini application

The current complete replacements are the pit-stop handler, both vehicle
selection handlers, the pre-race menu input handler and item renderer, the linked-object vehicle
updater, the USA race/AI control body, the USA scene builder, the USA
per-frame 2D dispatcher, the USA race frame state machine, the USA vehicle
physics body, the USA [race core](race-core-source.md) bodies (cameras, race
setup, wall collision, engine, track triggers, object spawner, vehicle movement,
pace control and waypoint progress), the smaller USA
[race helpers](race-helpers-source.md), the USA [menu screens](menu-screens-source.md), the
[main loop and state dispatcher](game-states-source.md) and the
[sound-effect requests](engine-audio.md). The USA generation input has no hook and no
instruction patch left. Their evidence pages are linked from the report and from the registry. They are behavioral source, not byte-matched
preservation.

High-value future work is not simply the next large unnamed function. The best
candidates are clusters where several fragile mechanisms share one owner:
scene/object iteration, visibility and interpolation, display-list emitters,
race launch, remaining cheat gates, and gameplay state that should
become a documented mod capability. Some fixed-address runtime work should not
be migrated merely to raise the percentage; it needs a scheduler, threading,
or host-service design instead.

The target remains 100% decompilation. The route is incremental and evidence
led: recover complete units, prove them independently, harden the data model,
then undertake preservation matching without mixing that baseline with port
enhancements.
