# Decompilation approach

Status: **All declared USA code has recovered source**. It is behavioral source, not a
byte-matching build of the original. The long-term target is preservation quality.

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
run the normal port checks. All current source is at this stage.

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
- **reference source:** entries in a `[[reference]]` table. They have complete, proven
  source that the port does not link, because the host supplies the service or the
  recompiled original still runs. They count as source, and the report shows separately
  how much of the total the game links;
- **code bytes:** ranges covered by complete source divided by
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
   Use `[[reference]]` and `guest/os/` for a function that the port must not link, such
   as device access, exceptions, or a service that the host replaces.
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

## Shared guest headers

Every guest source uses one set of types, records and names:

| Header | Content |
| --- | --- |
| [types.h](../guest/types.h) | Base types and the accessors `S16_AT(address)`, `F32S(address)` and so on |
| [race_records.h](../guest/race_records.h) | `Vehicle`, `Racer`, `Part`, `Engine`, `ModelPart` and `Pad`, with size and offset assertions |
| [guest_globals.h](../guest/guest_globals.h) | Globals and services that more than one source uses, and the bounds of the [expanded race tables](race-fields.md) |
| [race_world.h](../guest/race_world.h) | `TrackHeader` and the records it points to, car shapes and models, race times and race services |
| [track_effects.h](../guest/track_effects.h) | Smoke puffs and tire marks |
| [records.h](../guest/records.h) | Saved lap records and best races |
| `host_settings.h`, `host_presentation.h`, `host_lifecycle.h` | [Every call to the port](guest-host-seams.md) |

- **One name for each global.** An address that two sources use is bound in
  `guest_globals.h` only. A global that one source uses stays in that source.
  `guest/symbols.ld` binds only what the C needs as a real symbol.
- **One layout for each record.** A race, track or effect table that two sources
  use has one `struct` in these headers. Sources read it by field. The remaining
  repeated addresses belong to the frame, menus, pit crew, Controller Pak and
  sound. The test lists them, and that list may only shrink.
- **The host repeats few fields.** `src/lambo_vehicle.h`, `src/lambo_race_field.h`
  and `src/lambo_track.h` declare only what the port reads. The test compares each
  field and record size with the guest `struct`.
- **Scratch globals keep neutral names.** The original keeps its locals in fixed
  globals, and one halfword means something else in each function. `0x8009869C`
  is a vehicle, a pit box, a smoke puff or a track segment. A source can give
  such a slot a role with an alias, `#define trail scratch_vehicle`.
- **Unknown stays unknown.** `D_XXXXXXXX`, `field_XX` and `unknown_XX` are names
  that wait for evidence.
- **Services keep their symbol.** `play_sound` is an alias of `func_80066F84`.
  The entry, the registry and the evidence use the recomp's symbol.

`tests/test_guest_globals.py` checks these rules without a ROM. A test that reads
guest C by symbol expands the aliases with `tests/guest_names.py`.

### Race state is not one record

The race state between `0x800CE684` and `0x800CE818` stays as named globals. It
looks like one block in the USA program, but the evidence is against a `struct`:

- **The Japanese program places the values apart.** The menu choices moved by
  `0x9810` and the group from `player_count` to `race_round` by `0x980C`.
  `show_mph` and `pause_menu` moved to `0x8008CA52` and `0x8008CA56`, about
  230 KB from the others.
- **The order differs.** The scratch float `work` follows `lap_count` in the USA
  program and comes `0x40` bytes before it in the Japanese one.
- **Unrelated values are mixed in.** Scratch floats, a triangle pointer and
  fixed-point halves sit between the race settings.

So the linker placed separate globals here. A `struct` would claim a layout that
the original does not have, and that would not fit the Japanese program. The
addresses come from matching instructions in both programs. Forty-one addresses
in this range have a single match, some with one witness only. Ten named globals
have no match yet, `race_difficulty` among them.

### Verification

Status: every ROM parity test passes on this layout. Moving to these headers left
100 of the 112 guest objects byte-identical. The other twelve were also compared
with their previous build in an emulator, and no difference was found.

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

`absorbs`, `notes` and `size` are optional. `size` corrects a declared range that was cut
short or padded. A `[[reference]]` table takes the same fields. Every other replacement field is required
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

Every declared function of the USA program has complete, proven source. The report
splits it in two groups:

- **Linked source** (`[[replacement]]`): the game itself, its menus, audio code and math.
  The game runs this source instead of the recompiled original. The USA generation input
  has no hook and no instruction patch left.
- **Reference source** (`[[reference]]`): the [system library](system-library-source.md),
  which works the console's devices, threads and exceptions. The host replaces these
  services, so linking the source would break the port. It records what the original does.

The C source is behavioral. Tests compare it with the original on finite sets of inputs.
Only the hand-written assembly in `guest/os/*.s` is byte-matched. So this is full
coverage of the code, and not a matching decompilation: the original compiler, file
layout and data files are not reconstructed. The report does not measure data. The
Japanese program is not covered either.

Useful next work is to give unknown fields names, to replace fixed addresses with
recovered data structures, and to match bytes where the original compiler is known.

The route stays incremental and evidence led: harden the data model, then undertake
preservation matching without mixing that baseline with port enhancements.
