# Guest bridge inventory

Status: **Confirmed source inventory**, inspected at `b5ae30c` on 2026-11-07.
Migration suitability below is an engineering assessment, not a verified
reconstruction. No runtime or new ROM-oracle measurements were made for this
inventory. This is the bridge inventory for the audit requested by
[#393](https://github.com/alondero/automobililamborghini-recomp/issues/393).

The input table below is the pre-migration inventory. Current source ownership and
verification for those replacements live in [vehicle selection](guest-vehicle-select.md),
[menu input](menu-input.md) and [vehicle update](vehicle-source.md). The rows for
warp, LOD, HUD, sky, flare, Track Lab and the race tables describe the current source.
[Calls from guest source to the port](guest-host-seams.md) lists every remaining call.

## Still host-owned, and why

| Code | Reason |
| --- | --- |
| [VI](../src/lambo_vi.cpp) | Runs on the VI thread. It adapts the console library, not the game. |
| [Save states](../src/lambo_savestate.c) | Files, native threads and whole-RAM copies. |
| [Graphics task corrections](../src/lambo_graphics_task.cpp) | One bounded walker corrects the output of many emitters. Moving it needs command parity for each of them. |
| [Track Lab](../src/lambo_track_patch.cpp) | File parsing and guarded validation. |
| [HUD brackets](../src/lambo_hud_widescreen.c) | No generated hook is left: guest emitters send ordered requests. The host remembers which bracket is open between requests. Guest patches may not keep such state, because a save state does not hold it; `guest/patches.ld` rejects it. |
| [Sky](../src/lambo_sky_widescreen.cpp) | No generated hook is left. The wide panorama needs buffers outside the console's 8 MiB, and the host's night, rain and imported-course textures. |
| [Reset](../src/lambo_reset.c) | Still writes the game state and stops the sound from the host, before the guest's update. A guest version would follow the race launch. |

## Layouts the host repeats

The host cannot use the guest records directly, because its view of guest memory
has a different byte order. It declares the few fields it needs and reads them by
offset. [test_guest_globals.py](../tests/test_guest_globals.py) compares every one
with the guest record.

| Host schema | Guest record | Fields |
| --- | --- | --- |
| [lambo_vehicle.h](../src/lambo_vehicle.h) | `Vehicle` | Flags, model, channel, category, position, facing, parent, velocity, speed, engine speed, pedals, gear, steering, tire grip |
| [lambo_race_field.h](../src/lambo_race_field.h) | `Racer` | Status, target pace |
| [lambo_track.h](../src/lambo_track.h) | `TrackHeader`, `StartRecord`, `TrackSegment`, `VisibilityRow` | List pointers, starting grid, sky textures, road list |

The race state stays as separate addresses on both sides.
[Decompilation approach](decompilation.md#race-state-is-not-one-record) says why.

## How to read the inventory

**Host access** means handwritten code reads or writes emulated RAM.
**Generated hook** means checked-in generation inputs inject a call or modify a
register at a particular guest instruction. **Relocation** means substituting
an address while preserving the instruction's operation. A single feature can
use all three. Host `MEM_*` accessors account for the word-swapped RAM image;
guest source would instead use big-endian MIPS layouts.

The hook source of truth is
[gen_syms_toml.py](../scripts/gen_syms_toml.py), supplemented by
[race_field_patches.py](../scripts/race_field_patches.py). Generated C is not
evidence of recovered source. Source migration must first establish complete
function boundaries and compare behavior against ROM-derived execution.

## Input and gameplay bridges

The [ranked shortlist](guest-source-candidates.md) records detailed layouts,
owners, evidence and parity plans for selectors, menu input and vehicle update.

| Area and code | Mechanism and ownership | Disposition |
| --- | --- | --- |
| [Pedals](../src/lambo_analog_throttle.cpp), [brake](../src/lambo_analog_brake.cpp), [steering](../src/lambo_steering.cpp) | Host atomics/settings feed game-thread generated hooks inside `func_80019D20`; hooks read/write guest fields, and steering also rewrites a loaded register. | Rank 3 as one complete updater; host sampling remains outside guest source. |
| [Menu stick](https://github.com/alondero/automobililamborghini-recomp/blob/b5ae30c/src/lambo_menu_stick.cpp) | Four generated register substitutions in `func_800427D4`; host only scales a value using an atomic setting. | Rank 2: recover the full handler before replacing the hooks. |
| [Cheats](../src/lambo_cheats_runtime.cpp) | Generated register substitutions in selectors, setup menus and the boot dispatcher's timer block. Host exposes flags, guest code owns writes. | Selector pair is rank 1. Timer and reverse gates sit inside larger owners; existing extracted-block tests do not establish standalone callable functions. |
| [Driving assists](../src/lambo_driving_assists_runtime.cpp) and [replay](../src/lambo_replay_runtime.cpp) | Game-thread hooks consume host-produced input or recording state and modify guest controller data at dispatch timing. | Retain host device/recording policy. Recover a named guest input-consumption seam before considering source migration; avoid changing menu edges or replay order. |
| [Pit service](../guest/pit_stop.c) | Complete compiled guest replacement, host setting query only; original entry preserved. | Completed pattern, not a new candidate. [Parity evidence](automatic-pit-stops.md) defines the verification standard. |

## Non-input bridges

| Area and code | Mechanism and guest state | Timing and ownership | Migration assessment |
| --- | --- | --- | --- |
| [Object interpolation](../src/lambo_interpolation.cpp) | Named guest calls `lambo_scene_object_begin(object)` and `lambo_scene_object_end()` from the [scene builder source](scene-builder-source.md), around each list object. Host reads relocated vehicle flags and viewport halfword `0x800CE6A6`; writes 64-bit extended GBI commands through the u32 display-list cursor `0x800A39CC`. | Guest game thread builds each viewport's list. Object/viewport IDs must survive culling and reorder; body/wheel order determines linear versus automatic matching. | Object iteration is guest source, so the stack-slot hook is gone; tag emission itself is still host code writing through the cursor. Keep RT64 interpolation semantics. [Existing tag tests](../tests/test_interpolation_tags.cpp) check policy; the [scene builder parity test](../tests/test_scene_builder_parity.cpp) checks call order and arguments. |
| [VI promotion](../src/lambo_vi.cpp) | Host-only copying of two 0x30-byte libultra contexts reached through u32 pointers `0x8008D1A0/0x8008D1A4`; forwards mode, framebuffer and black state to host VI functions. Invalid pointers are a no-op. | Runtime VI callback thread, as specified in [lambo_vi.h](../src/lambo_vi.h) and called from `vi_cb` in [main.cpp](../src/main.cpp). This is outside the normal game-thread guest-hook model. | Retain as runtime adaptation for this audit. Replacing it requires a scheduler/VI synchronization design, not just decompiling gameplay. [VI context tests](../tests/test_vi_context.cpp) cover the bridge. |
| [Developer save states](../src/lambo_savestate.c) | Guest call `lambo_frame_run()` from the [state dispatcher](game-states-source.md); host snapshots low 8 MiB plus relocated race storage `0x80900000..0x80924000`, normalizes corrected fog words, and relinks native thread contexts on load. | SDL publishes atomic requests; game thread copies RAM at a fixed dispatcher boundary. Native renderer/VI/audio threads are not parked by the guest cooperative scheduler. Native stacks are not serialized. | Retain host filesystem, snapshot and native-runtime work. The dispatcher's source keeps no value on a stack that a restore replaces; it cannot turn RAM snapshots into complete execution snapshots. |
| [Developer warp](../src/lambo_warp.c) | The host checks a request and answers `lambo_launch_option`. The guest function `launch_race()` in the [state dispatcher](game-states-source.md#the-race-launch) makes every store, stops the sound and sets state 7. The host reads the state word and writes nothing. | SDL publishes an atomic request; the game thread takes it at the start of an update. The guest then waits for queued menu frames without blocking the message loop. | Done. [Host tests](../tests/test_warp.c) and [guest tests](../tests/test_race_launch.cpp) need no ROM. |
| [Track Lab corrections](../src/lambo_track_patch.cpp) | The [race setup source](race-setup-source.md) sends the `TRACK_LOADED` request through the manual call `lambo_race_seam`; host reads the track header through pointer `0x80098238` and circuit s16 `0x800CE794`. The header fields come from [lambo_track.h](../src/lambo_track.h). Writes signed-halfword entries in 20-byte PVS rows only after circuit, shape, hash and every expected-old-value guard pass. Also reapplies after snapshot load. | Game-thread post-load/post-restore mutation; immutable package is atomically published. File parsing and allocation stay outside `apply_to_active_track`. Rejection is read-only. | Retain host package ingestion and validation. The post-load event and the header fields are named; wholesale track-loader reconstruction has little additional payoff for this bounded correction. [Tests](../tests/test_track_patch.cpp) and [interop checks](../tests/test_track_patch_interop.py) already cover the guarded operation. |
| [Scene visibility and LOD](../src/lambo_no_lod.cpp) | Value-returning guest calls from the [scene builder source](scene-builder-source.md#host-seams) supply the radius, both view-cone cosines, the scenery decision, row entries, the drawn-list index and the car distance. The host writes no guest memory. It reads the visibility rows to widen them, by the layouts in [lambo_track.h](../src/lambo_track.h). | Game thread during world draw, per viewport. The guest keeps one radius and cone for a whole walk, so a live toggle takes effect at the next one. The cone follows the field of view, whatever the no-LOD setting is. | Done, except that the widened row still reads guest rows. Preserve authored-entry order, culling and list capacity; [policy tests](../tests/test_no_lod_policy.cpp) cover policy, [radius tests](../tests/test_no_lod_radius.cpp) the radius, and the [scene builder parity test](../tests/test_scene_builder_parity.cpp) is the whole-function oracle. |
| [HUD alignment](../src/lambo_hud_widescreen.c) and [sky extension](../src/lambo_sky_widescreen.cpp) | Every emitter is guest source. They send ordered requests through `lambo_hud_anchor` ([2D dispatcher source](hud-dispatch-source.md)), `lambo_flow_seam` and `lambo_flow_sky_visible` ([race frame source](game-flow-source.md)), and `lambo_race_seam`. The host appends extended display-list commands through the shared cursor `0x800A39CC` and adjusts matrices. Sky uses task pointer `0x800A2BFC`, viewport s16 `0x800CE6A6`, and task-owned extension storage. | Guest producer thread before task submission; sky storage reuse follows the original task-buffer fence. | Host-owned; see the reasons above. The lens flare needed no state, so [guest/sun_flare.c](../guest/sun_flare.c) writes its own bracket. See [HUD](HUD.md) and [sky lifetime evidence](sky-panorama.md). |
| [Rear-view mirror](../src/lambo_mirror.cpp) | The view is guest source, [mirror_view.c](../guest/mirror_view.c). It asks `lambo_mirror_shown` and sends two requests through `lambo_flow_seam`. The host builds two lists in its own memory for each task and appends a call to each. For one log line it reads the counts of the frame: s16 `0x8008C184`, `0x800986B8` and `0x800A2FBA`, u32 `0x800A39CC` and `0x800A2BFC`. | Game thread, while it builds a race frame. The end of a view uses the memory that its beginning opened, whatever the task pointer says then. Without a known task or memory there is no mirror. | Host-owned. The guest could pass the counts with the call. [Mirror tests](../tests/test_mirror.cpp) cover the commands, and [name tests](../tests/test_guest_globals.py) the addresses. |
| [Producer display-list corrections](../src/lambo_graphics_task.cpp), [fog](../src/lambo_fog_widescreen.cpp), [texture bounds](../src/lambo_hud_texture_bounds.cpp) | Generated hook at runtime `0x80005728`, before task publication. Host validates the two USA task slots and microcode identity, walks F3DEX lists, then edits exact texture clamp contracts and fog words. Fog uses player/circuit halfwords and retains authored-word bookkeeping for snapshots. | Guest producer thread after asset loading/list construction and before `osSendMesg`; the task reuse fence protects mutation. Both renderers consume corrected lists. | A guest emitter reconstruction could author correct commands directly, but the shared bounded walker already consolidates several emitters and assets. Preserve this ownership; do not move writes to renderer threads. Exact command parity plus visual checks would be needed. GPU driver selection/advisory in [rt64_renderer.cpp](../src/rt64_renderer.cpp) is host platform policy, not guest-source work. |
| [Expanded race tables](../scripts/race_field_patches.py), [layout constants](../src/lambo_race_field.h) | Mechanical relocation scans verified USA ROM LUI/indexed references and replaces direct accesses with addresses in `0x80900000..0x80924000`. It does not relocate already materialized pointers twice. Vehicle stride is `0x10C`, racer stride `0x84`; [lambo_vehicle.h](../src/lambo_vehicle.h) and the layout constants declare the fields the host uses. | Build-time generation; replacements execute at the original guest instruction on its owning thread. Host race setup also initializes the expanded tables. | Do not count each relocation as semantic source-migration value. Preserve the relocated layout in any migrated guest function. The same generator separately contains semantic AI rank clamps, minimap palette wrapping, digit extensions and larger pool limits; those require behavior checks rather than address-equivalence checks. See [race fields](race-fields.md) and [relocation tests](../tests/test_race_field_patches.py). |

## Related work and evidence limits

[#338](https://github.com/alondero/automobililamborghini-recomp/issues/338)
owns regional address/layout selection; moving an address into guest C does not
make it region-independent. [#394](https://github.com/alondero/automobililamborghini-recomp/issues/394)
owns the broader gameplay-extension contract. Asset replacement is a separate
concern from gameplay state ownership; the
[mod API boundary](mod-api.md#asset-replacement-boundary) keeps it outside a
unified override namespace.

The original premise of
[#337](https://github.com/alondero/automobililamborghini-recomp/issues/337)
must not be used as a USA migration blocker. Current
[architecture](architecture.md) and [force-stub checks](../tests/test_force_stub.py)
describe USA's single text section and incomplete/overlapping function bounds;
JP has a separately described overlay. This inventory did not re-prove the
cartridge mapping or execute those tests.

For any replacement, compare persistent RAM and ordered guest-service calls
against an independent ROM oracle, preserving existing semantic enhancements
and relocations. Display-list work additionally needs command-stream and visual
evidence; runtime work needs concurrency/lifetime evidence. A host unit test of
an existing policy is useful input but is not proof of complete guest parity.
