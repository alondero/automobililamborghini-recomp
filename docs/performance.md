# Lower-hardware performance audit

Status: source-confirmed opportunities, with inferred priorities. Audited from
commit `5471d89` on 2026-10-02. The first three changes are tracked by
[issue 264](https://github.com/alondero/automobililamborghini-recomp/issues/264).
This is not a measured minimum hardware specification.

The ranking considers expected benefit, how clearly the source establishes
the cost, and whether a change can be verified without changing game timing or
guest layouts. It does not claim measured game-wide speedups. A CPU saving
cannot improve a GPU-bound frame, and a graphics preset trades visual quality
for less work.

## Circuit 4 wet stress investigation (2026-11-16)

This investigation uses desktop Release builds from `b6f92ebe`, a Ryzen 9
3900X and RTX 3080, Windows display driver `32.0.16.3020`, and a
3840x2160, 120 Hz display. The stress case is a single race, 16 cars, Wet
weather, Heavy Modern rain with camera drops, D3D12, 4K internal resolution,
4x MSAA, 16 shadow rays, softness 0.5, a 60 Hz presentation target, no HD
texture pack, unlimited distance and expanded visibility on every circuit.
Circuit 4 is circuit index 3. Time trial is unsuitable: it spawns only one car.
The ordinary Circuit 4 visibility settings are tested separately; they are
not silently substituted for the stress case.

### Cost classification and controls

The dominant stress cost is **host graphics processing and renderer
submission**, followed by **GPU shadow receiver work**. A 15-second Windows
thread-counter sample recorded 10.156 CPU seconds on GfxThread and 9.344 on
RT64Workload, versus 0.578 on the busiest guest thread and 0.156 on SP.
Concurrent threads' times must not be added to obtain frame time. The accompanying
suspended-thread RIP samples are wall samples, not an on-CPU percentage profile.
They point to RSP vertex processing, draw submission and frame matching, not
evidence that a particular guest function is an optimization target.

Initial controls used the same parent-checkout executable (SHA-256 prefix
`3be40033dbc05088a`) and a 900-update fixed input trace:

| Control | Elapsed, including startup | Observation |
| --- | --- | --- |
| Rain on, RT off | 59.20 s | Heavy sections still around 8–10 graphics workloads/s (`game_fps`); RT is not the only bottleneck. |
| Rain off, Wet weather retained, RT on | 32.40 s | Post-startup reporting windows held about 30 graphics workloads/s (`game_fps`). Dry weather would also change fog and AI. |
| Rain and RT on, 1440p | 61.35 s | Heavy sections still around 8–11 graphics workloads/s (`game_fps`); fewer pixels do not remove CPU overhead. |

These are single-run diagnostic controls, not repeated estimates of savings.
The initial full-load run used 2,442 updates and is not elapsed-time comparable
with this table. Existing paused Circuit 4 GPU evidence in this document
already includes traversal patch 0039; its benefit cannot be claimed again.
Steady-state I/O and synchronization were not separately traced. Neither has
evidence supporting a guest rewrite here; fences protecting task buffers must
remain intact. Guest logic has no measured hotspot justifying decompilation.

### Ranked opportunities and remaining leads

**Measured opportunities:**

1. **Rain display-list construction — implemented host fix.**
   `src/lambo_rain_runtime.cpp`: `lambo_rain_road` → `current`/`animate` →
   `emit` → `face_commands`/`face_alpha`. Road hooks at USA `0x8000CF2C`
   and `0x8000D7C0` belong to `func_8000A6C0`, whose actual entry is
   `0x80009AC0` (the generated symbol suffix is not its entry address).
   Publication is in `func_80006018`, entry `0x80005418`, now
   `guest/task_submit.c`, before it sends the task.
   The two task slots, segment-record pointers, animation clock, native cursor
   and failure paths remain owned by the guest graphics thread; see
   [rain contracts](rain.md). The replacement eliminates 20 of every 21 vertex
   load commands and redundant adjacent primitive-color writes, without
   removing triangles or changing their order. Vertex transformation itself
   still remains. Expected beneficiaries are rain-heavy CPU-limited desktop
   scenes and potentially weaker CPUs; Android performance is unmeasured.
   Confidence in command equivalence is high; performance evidence is confined
   to the measured desktop workload. Effort is small. Main risks are extended
   vertex-cache limits, alpha restoration at animated boundaries and mods that
   rewrite cached geometry without the existing invalidation events. Native
   slots 0–31 are preserved; a mod retaining vertices in extended slots 32–94
   across a rain hook must reload them (camera rain already uses that bank).
   Disabling rain is cheaper but removes the requested effect. Recovering the
   caller into readable C would add maintenance value, not demonstrated speed.
   Validation uses the frozen producer and the repeated comparison below.

2. **Bound visibility — configuration alternative, not a code speedup.**
   `src/lambo_no_lod.cpp`: `lambo_no_lod_radius` supplies the radius that the
   world builder uses in place of its `float[6][5]` table at `0x80088FD0`, in the
   tests at `0x8000D370` and `0x8000D568`. Visibility expansion
   replaces row reads at `0x8000D058` and the loop bound at `0x8000D904`.
   Returning Circuit 4 to its normal visibility row and a 1.5 distance setting
   avoids processing many distant road segments and their rain lists. The
   first 900-update pilot held 30 graphics workloads/s (`game_fps`) with 4K,
   rain, 16 cars and 16-ray RT retained. Longer runs below exposed small dips
   and establish the practical 8-ray alternative. Confidence is limited to the
   tested route and hardware. Effort is a settings change; risk is distant pop-in and changed
   visible scenery. Benefits span CPU submission and GPU work. No guest
   decompilation is needed. Validate the full trace and tunnel/portal views;
   keep unlimited visibility available for users accepting its cost.

**Profiling leads, not claimed improvements:**

3. **RT receiver traversal.** `src/lambo_rt_shadows.cpp` supplies the scene;
   `lib/rt64/src/render/rt64_sun_shadow_pass.cpp`,
   `SunShadowPass::recordReplacement`, records the receiver pass;
   `SunShadowReceiverPS.hlsl` and `SunShadow.hlsli` execute the pixel/ray work.
   The measured full-load pilot reports receiver medians around 21–24 ms in
   120-sample windows, versus AS-build medians around 0.6 ms. GPU timing
   overlaps CPU work and must not be added to CPU frame time. A possible
   experiment would mark proven opaque cached static geometry opaque in its
   BLAS and avoid forced candidate handling for it. It must retain moving
   geometry's originating-face exclusion, alpha-cutout coverage and unsupported
   material fallback. Traversal-order effects and the shared shader contract
   are unresolved; savings are **unmeasured**. Effort/risk are medium to high.
   High-resolution RT workloads could benefit, depending on hardware. Cheaper
   alternatives are fewer rays, lower resolution or no change; AS rebuild
   optimization is a lower priority on this evidence. Before implementation,
   require at least 10% lower receiver GPU median and 0.5 ms lower frame GPU
   time, exceeding repeated-run variation, with no >5% tail regression.
   Use an independent pre-change shader/scene-builder GPU oracle, cutout and
   self-shadow fixtures, then five alternating A/B pairs under the fixed
   settings below. Do not infer visual equivalence from readable source.

4. **Remaining frame matching — tested and rejected as a session change.**
   `lib/rt64/src/hle/rt64_game_frame.cpp`, `GameFrame::buildCallKeys` and
   `matchScene`, own transform/tile/look-at pairing from current and previous
   draw workloads. A trial suppressed adjacent exact keys before the existing
   sort/unique stage, preserving every identity field and matching the original
   call-by-call reference. One pilot changed elapsed time from 52.14 to
   51.69 seconds, insufficient to establish a material gain. The patch was
   discarded. Rain still produces many distinct draw calls; exact keys do not
   establish that their transforms or state can be merged. Further work needs
   a CPU profile of the residual matching cost. Confidence in a future saving
   is low; effort medium, interpolation/mod risks significant. The cheaper
   response is the retained rain fix or no renderer change.

The discovery binary's ASLR base was `0x7ff663ee0000`. Its host RVA/runtime
entry examples were `lambo_rain_road` `0x4e320` / `0x7ff663f2e320`,
`GameFrame::buildCallKeys` `0x626cb0` / `0x7ff664506cb0`,
`GameFrame::matchScene` `0x628bc0` / `0x7ff664508bc0`, and
`SunShadowPass::recordReplacement` `0x42e7e0` / `0x7ff66430e7e0`.
These belong only to the identified discovery binary, not later builds.
GPU shaders have no guest runtime address. Resolve host symbols against each
executable and its loaded base; do not reuse those PCs across builds.

### Behavior reference and benchmark protocol

Five accepted stress runs per binary, after warmup:

| Metric | Baseline | Rain batching and alpha suppression |
| --- | --- | --- |
| Median time for 900 verified updates, including startup | 78.68 s | 56.48 s |
| Run range | 72.32–87.92 s | 55.81–60.46 s |
| Slowest steady five-second graphics-workload/presentation rate | 4.6 / 4.6 Hz | 8.6 / 8.6 Hz |
| Range of steady frame-wall-time window means | 22.1–152.1 ms | 19.0–82.3 ms |
| Range of steady GPU-time window means | 13.9–47.6 ms | 13.8–30.1 ms |
| Range of steady matching-time window means | 1.9–44.3 ms | 1.3–16.3 ms |

Median elapsed fell **28.2%**; every candidate run was faster than every
baseline run. This is not a 28.2% FPS claim, a matched-frame GPU comparison,
or evidence of 60 Hz presentation. Unlimited visibility still fails the
raceability gate. Paired elapsed seconds were A/B: 76.93/56.48, 72.32/55.81,
87.92/60.46, 78.68/56.10, 81.06/57.58. Boost clocks and unrelated desktop
activity were not locked; the alternating order and ranges expose variation
rather than hiding it. The changes were measured together, so their individual
contributions are not isolated.

The baseline executable SHA-256 is
`d23dd48a6921270d4c75a934b1c768703374bae5df1d68f708fe82679ce60284`;
the measured candidate is
`7b1c15a08ca4dc8b81b434b2129d7f19cd28e16915ae5326bc2bd942f0915e1f`.

The longer practical test used all **2,442 verified dispatcher updates** per
run, around 81 seconds of input plus startup, with the same candidate binary.
Three runs each alternated normal Circuit 4 visibility at 16 and 8 rays:

| Bounded-visibility configuration | Median elapsed | Steady graphics workloads/s | Actual presentations/s | GPU window means |
| --- | --- | --- | --- | --- |
| Baseline, 16 rays (one control run) | 86.07 s | 25.5–30.1 | 25.5–30.1 | Not used for a repeated GPU claim |
| Rain fix, 16 rays (three runs) | 84.19 s | 29.2–30.0 | 29.2–31.2 | 13.5–23.7 ms |
| Rain fix, 8 rays (three runs) | 84.06 s | 29.9–30.1 | 32.5–57.9 | 10.1–15.9 ms |

The **8-ray configuration passes the steady-workload gate** on this route.
It retains 4K, 16 cars, Heavy Modern rain, camera drops, RT and 4x MSAA.
Use `no_lod=true`, `no_lod_circuit=[true,true,true,false,false,false]`,
`draw_distance=1.5`, `rt_shadow_rays=8`, `rt_shadow_softness=0.5`.
This restores the authored Circuit 4 visibility row while keeping scaled
distance and the global detail enhancement. Fewer shadow samples and bounded
visibility are quality tradeoffs, not equivalent-output code optimizations.
It is a tested racing workload, not a whole-race/lap-completion proof or a
locked 60-presentation/s guarantee. The 16-ray setting is close to the native
target but misses the strict gate in one run. No player's saved settings were
changed by these isolated experiments.

[Retained measurements](evidence/circuit4-rain-2026-11-16.json) include every
reporting window, both warmups, run variation, build identities and the longer
configuration comparisons. Raw captures and logs remain local.
The final rebuilt executable is SHA-256
`1121d8a4abf22d82501a07ac28a3145ccbd27be837cdb553ab0729e04ef08833`;
all 20 PE section payloads match the measured candidate byte for byte.
The Release build and four focused CTests passed (rain geometry, rain
producers, weather bridge and sky). Python discovery ran 436 tests successfully,
with 24 skipped. Documentation
and branch whitespace checks passed. Independent standards and behavior reviews
found no production defect; their benchmark-completion and state-oracle findings
were addressed. Mobile/Vulkan runtime and arbitrary third-party mods remain
untested for this change.

`tests/rain_reference.h` remains frozen at the pre-cache `e053389` producer.
The host test compares all encoded vertex bytes, ordered triangle identities,
effective per-face alpha and rendering-state boundaries against that independent
implementation. It covers both task slots, Retro/Modern, animation, pause,
multiple views, invalidation, maximum-size meshes and allocation failures.
The old producer fails the added batched-load-count requirement. The reference
does not depend on the replacement's command offsets. Moving-race captures
differ even with identical binaries because rain uses wall time; they are not
a pixel-equality oracle. Capture runs also force a diagnostic presentation path
and incur readback/I/O overhead, so they are excluded from performance results.

`tools/benchmark_circuit4.py` stages an isolated profile, weather package and
controller pak, launches a bounded race and rejects incomplete replays even
when the process exits normally. The first 900 dispatcher updates of
`recordings/circuit-4-time-trial-car-0.jsonl` provide fixed input in race mode 2,
warp `4:3:0:1`. Input verification is not a whole-world deterministic-state
checksum or proof of lap completion. The USA ROM SHA-256 is
`cab2467684a58bc19c787423d704a961aa497629763367d9fe691172de58591c`.
The trimmed replay hash is
`9372b25723502024e4049f82c701b83296179ed639f23717b799fa8ec4c30e25`;
the weather package hash is
`51caca56b50a9c48bb05ec6373ff86f3ccebd8a644d61748b1ece8fac1f9a5eb`.

The confirmatory comparison uses fresh baseline and candidate builds from
the same checkout/dependencies/toolchain, one full warmup per binary excluded,
then five pairs in order AB, BA, AB, BA, AB. No captures, sampler, compiler or
test suite runs alongside them. Elapsed includes startup; steady-state timing
summaries exclude the first five-second report. The confirmatory acceptance
gate, chosen after discovery pilots but before these repeated runs, is at least
10% lower median elapsed with unchanged behavior. Raceability is a separate
gate: every measured steady reporting window at least 29.5 graphics workloads/s (`game_fps`).
The 60 Hz target is not evidence of 60 presentations/s. `game_fps` counts
graphics workloads, `present_fps` counts successful presentations, and the
native replay separately verifies dispatcher updates. Frame/workload CPU wall
timings include waits; GPU timestamps and shadow-stage percentiles are reported
separately. Five-second averages/maxima are not per-frame p95 or 1% lows.

Example, once the weather package is built:

```text
python tools/benchmark_circuit4.py --weather build/jp-weather/lambo_jp_weather.nrm --exe build/lamborghini_modern.exe
python tools/benchmark_circuit4.py --weather build/jp-weather/lambo_jp_weather.nrm --case bounded-distance --updates 2442
python tools/benchmark_circuit4.py --weather build/jp-weather/lambo_jp_weather.nrm --case bounded-8-rays --updates 2442
```

Local raw runs, logs, captures, build identities and rejected experiments are
under ignored `artifacts/circuit4-perf/`. No generated guest code was edited.

## v0.11.0 race comparison (2026-11-10)

The [retained aggregate results](evidence/v0.11.0-performance.json) compare
v0.10.0, v0.10.3 and gameplay commit `8d208f2` in 45 accepted Circuit 1 race
runs. Presentation FPS includes interpolation; gameplay still targets 30 Hz.

| Configuration | v0.10.0 | v0.10.3 | Current |
| --- | --- | --- | --- |
| Windows, basic six-car race | 60.0 | 60.0 | 59.9 |
| Windows, 16 cars, HD pack and RT shadows | 52.2 | 54.6 | 59.9 |
| SM-T720, basic six-car race, fixed 2x | 17.8 | 39.5 | 38.7 |
| SM-T720, 16 cars and HD pack, fixed 2x | 16.4 | 32.2 | 32.8 |
| SM-T720, 16 cars and HD pack, Auto | 5.1 | 24.5 | 24.5 |

These are medians, not a minimum hardware specification. Most of the tablet
gain was already present in v0.10.3. Android Auto also changes from 6x to 3x;
the fixed-2x rows hold the pixel scale. The Windows machine was deliberately
left busy with other work, and its overlapping ranges do not isolate code
effects. The Android native versions ran in a common benchmark Java shell.
The device does not support RT sunlight shadows and fell back from requested
4x MSAA to one sample. The evidence file records the hardware, methods,
presets, ranges and frame intervals.

Current Heavy Modern rain measured 47.6 presentation FPS on Windows D3D12
(run averages 33.0 to 57.8). The baseline releases do not provide the weather
feature. All three Android weather attempts crashed with startup SIGSEGV;
no wet-race FPS is claimed there. Desktop Retro and Modern rain use the
optional package described in [rain rendering](rain.md).

## Residual diagnostics and settings work (2026-11-10)

The SI input probe, 1P minimap outline offset and RT capture directory now
sample their environment settings once on first use. Changing the process
environment afterwards does not change these diagnostics. RT production skips
lap keys, reason strings, light formatting and GPU-cost bookkeeping when debug
logging is disabled. Debug and trace output retain their existing formats and
summary windows, including the final partial lap.

Visible settings pages check a shared port settings revision before scanning
the schema. Config setters, graphics Apply/window-mode changes, config loads,
cheat changes and player-name saves/clears/reloads invalidate it. A new writer
must call `lambo::settings::changed()` after updating frontend-visible values.
This counter only invalidates the menu; existing locks and thread ownership
still protect the data. It does not provide a coherent `GraphicsConfig` snapshot.

Opening settings or requesting a page forces a refresh. General/Graphics staged
edits keep refreshing, and the first refresh after Apply or Discard also checks
values that were held back while editing. Clean, unchanged pages return before
schema comparisons or player-name reads. `lambo_frontend_settings_tests` with
`--benchmark` compares forced schema checks with this no-op presentation path
and prints the number of checks performed. This measures settings work only;
it establishes no frame-time improvement.

One Windows x64 run with MinGW GCC 15.2.0, Release (`-O3 -DNDEBUG`), measured
10,000 forced checks at 66.2033 ms (10,000 schema scans) and 10,000 unchanged
visible-menu calls at 0.2056 ms (zero scans). The fixture used the existing
locally built dependency archives. The forced case runs the current full
refresh; it is not a measurement of the previous game executable.

The pump's `window_size()` lock and `current_graphics()` copy remain deferred
to [issue 265](https://github.com/alondero/automobililamborghini-recomp/issues/265),
which owns the cross-thread graphics publication contract. No additional
unlocked config reader was introduced.

## Ten opportunities

| Rank | Opportunity | Evidence and benefit | Result / follow-up |
| --- | --- | --- | --- |
| 1 | Optional low-hardware preset | Defaults select window-scaled rendering, MSAA2X, display-rate presentation, expanded geometry and 1.5x draw distance. Reduce pixels, samples, presentations and scenery together. | Implemented in Graphics, with Apply/Discard. |
| 2 | Capture drawing/camera environment overrides at startup | `lambo_config.cpp` previously searched the environment at every `no_lod`, draw-distance, fog and camera read, and parsed numeric overrides repeatedly. Drawing invokes several of these getters inside loops. | Implemented; live JSON-backed settings retain their atomics. |
| 3 | Skip hidden settings synchronisation | `lambo_frontend.cpp::render` refreshed the whole settings schema on every presentation, including ordinary gameplay. This includes string construction/lookups, variants, and the player-name mutex. | Implemented; hidden gameplay inputs skip refresh too. Menu-opening events use the frontend's own resolver. |
| 4 | Cache synthesized visibility rows | `lambo_no_lod.cpp` builds a row on each viewport walk; the policy scans the track records again even when the camera segment has not changed. | Measured, not adopted ([issue 266](https://github.com/alondero/automobililamborghini-recomp/issues/266)). In races a safe validation cost as much as a rebuild, 0.3 to 1.3 microseconds per viewport walk on average. See the [no_lod audit](no_lod_audit.md#14-addendum-2026-10-29-synthesized-row-caching-measured-not-adopted). |
| 5 | Reduce fog preparation work | The earlier renderer-side rewrite is now part of the shared HUD/fog producer walk. Active custom fog still made sparse correction-table lookups for unrelated commands. | A private correction bitmap skips unrelated lookups; authored-word tracking and restoration remain intact. [Issue 267](https://github.com/alondero/automobililamborghini-recomp/issues/267) records the original traversal proposal. |
| 6 | Control rendering against a frame budget | Auto resolution and Display interpolation follow output demands, including high-resolution/high-refresh displays. Original resolutions and Manual refresh already exist. | [Issue 268](https://github.com/alondero/automobililamborghini-recomp/issues/268). Measure CPU/GPU separately before adaptive resolution or a presentation ceiling. Android Auto now has a fixed pixel-rate budget; see [Android render cost](#android-render-cost-2026-10-29). |
| 7 | Reduce Windows guest-memory commit further | Patch 0012 already avoids committing the 4 GiB reservation, but the runtime still commits a 512 MiB accessible prefix on Windows. This is commit charge, not a measured physical working set. | [Issue 269](https://github.com/alondero/automobililamborghini-recomp/issues/269). Audit runtime/mod allocations and guards before smaller or demand commitment. |
| 8 | Evaluate PGO and selective LTO | Measured on Linux on 2026-12-24 and available as [opt-in settings](#link-time-and-profile-guided-optimization-2026-12-24). Generated functions deliberately preserve patchable, distinct entrypoints for mods. | [Issue 270](https://github.com/alondero/automobililamborghini-recomp/issues/270). Train representative replays and prove hook identity and floating-point behavior. |
| 9 | Tune worker concurrency on low-core CPUs | RT64 chooses raster compiler workers from half the logical threads, ubershader workers from threads minus two, and texture workers from a quarter. Normal shader workers already use idle priority. | [Issue 271](https://github.com/alondero/automobililamborghini-recomp/issues/271). Measure contention, startup and audio underruns before reducing concurrency. |
| 10 | Tune texture replacement residency for integrated GPUs | RT64 budgets replacements at two-thirds dedicated VRAM with a 512 MiB minimum. Existing LRU eviction, streaming and low-mip behavior should be reused. | [Issue 272](https://github.com/alondero/automobililamborghini-recomp/issues/272). Optional packs need residency/upload measurements; overly small budgets can thrash. |

Compiler experiments should follow the
[GCC optimisation reference](https://gcc.gnu.org/onlinedocs/gcc/Optimize-Options.html).
Avoid enabling fast-math, native CPU instructions, or whole-program folding as
an unmeasured shortcut. Dependency changes remain reviewable patches compared
with upstream, as required by [Contributing](../CONTRIBUTING.md).

## Implemented behavior

Low hardware stages 2x original resolution, supersampling Off (1x), no MSAA,
original presentation rate, and standard framebuffer precision. Resetting
supersampling is an extra low-hardware choice beyond the original preset
specification; it replaces saved X2/X3/X4 choices, and Auto resolution ignores
the setting. Apply disables expanded geometry and multiplayer fog/sky matching,
sets draw distance to 1.0 and `modern_vfx` to Original, and turns the 3D scene
effects and car reflections off. These values replace saved
choices and can be restored manually in that tab. Discard cancels both renderer
and scenery changes, including on a later unrelated Graphics save. Later
renderer edits are retained at Apply. The selector then resets to Keep current
choices; the normal configuration fields are persisted. Other Enhancement
settings, per-circuit preferences, camera, window, backend, controls and texture
packs are preserved.

The nine hot rendering/camera environment overrides are captured when
`load_and_apply_graphics` runs, before game/render threads start. That snapshot
is immutable during play. A test or a subsequent launch captures them again.
Reloading configuration while those threads run is unsupported, just as the
per-circuit arrays are startup-owned. Live setters still update the underlying
stored settings, and an active environment override retains precedence.

Only port settings synchronisation is skipped while hidden. The frontend's
draw/event processing still runs so queued context opens and prompts work.
Refresh happens before a requested open, before a queued Escape or mapped
controller menu press, and while a context captures input. Existing protection
for pending text/graphics edits is retained. The host and frontend dispatch use
the same read-only menu-event resolver, supplied by patch 0040. This retains
both controller bindings, the single-player profile and multiplayer device
profiles without copying the binding rules into the port. Repeated keydowns,
releases, axes and unrelated gameplay presses do not request hidden refreshes.
F1 and Android menu requests still use the explicit page-request path.
This addresses [issue 274](https://github.com/alondero/automobililamborghini-recomp/issues/274).

## Measurement and verification

The opt-in `lambo_config_benchmark` links the production getters and a fake
renderer publisher. It times 200,000 iterations of sixteen no-LOD reads plus
draw distance, fog scale and camera FOV: 3.8 million getter calls. The checksum
keeps the results observable. Startup and file writes are outside the timed
region. Its workload represents repeated configuration reads, not a measured
per-frame distribution.

Compare a baseline built from `5471d89:src/lambo_config.cpp` with the current
implementation using this same benchmark source, compiler and `-O3 -DNDEBUG`.
Use isolated matching JSON files, no override variables, and an idle machine.
Report multiple samples. The [testing guide](testing.md) gives the target and
run commands. Frame-time, energy and low-end hardware gains require separate
replay measurements.

The session used Windows, MinGW GCC 15.2.0, an AMD Ryzen 9 3900X
(12 cores / 24 logical processors), and RT64 D3D12. This is a development
workstation, not low-end hardware. Baseline and current benchmark builds used
`-std=c++20 -O3 -DNDEBUG`, the same benchmark source and supporting port files,
matching default JSON and no rendering/camera environment overrides. Samples
were interleaved after compilation and game runs stopped. Earlier samples taken
under compiler contention were discarded.

| Sample | Baseline getter time (ms) | Cached getter time (ms) |
| --- | --- | --- |
| 1 | 8858.19 | 7.4065 |
| 2 | 8467.58 | 8.0987 |
| 3 | 8510.56 | 6.8649 |
| Median | 8510.56 | 7.4065 |

All samples produced checksum `3.7e+06`. The large difference establishes the
cost of repeated environment lookup on this Windows CRT. It does not predict
the game-wide gain: actual getter frequency and the limiting CPU/GPU stage
have not been profiled. Linux/Android libraries and CPUs may behave differently.

Checks completed:

- `./build.ps1`: Release build passed; the supported scripts applied the
  existing dependency patches and freshly generated both ROM-derived outputs.
  A local four-job CMake compile pool kept the cold build within machine
  resources; no build-script or dependency behavior was changed.
- `ctest --test-dir build -R '^lambo_' --output-on-failure`: all 42 project
  tests passed. Dependency test suites were excluded; their existing timeout
  issue is tracked separately.
- `python -m unittest discover tests`: all 47 Python tests passed.
- `python tools/check_docs.py` and `git diff --check`: passed.
- `python tools/run_game_scenario.py scenarios/harness-smoke.json`: passed;
  1251 VIs, 601 swaps, state 8, all 600 replay frames consumed, capture and
  movement assertions passed.
- `python tools/run_game_scenario.py scenarios/frontend-rt64-smoke.json`:
  passed on D3D12; 1247 VIs, 601 swaps, state 8 and 600/600 replay frames.
- The same RT64 scenario with its isolated graphics fixture seeded to the
  Low hardware fields listed above passed: 1274 VIs, 601 swaps, state 8 and
  600/600 replay frames. This validates the resulting runtime configuration;
  preset selection/Apply/Discard and widget notifications are covered by the
  native frontend settings test.
- Independent standards and spec reviews found two UI details, both corrected
  before completion: programmatic preset edits now notify widgets, and queued
  remapped menu presses request refresh before the frontend processes them.
  Both rereviews passed with no remaining findings.

ROM-backed checks used the 4 MiB North American USA input with SHA-256
`CAB2467684A58BC19C787423D704A961AA497629763367D9FE691172DE58591C`.
No generated files, ROM data or private settings are committed.

Not verified: minimum hardware requirements, whole-game frame-time/energy
improvement, a played or visually inspected preset/menu session, four-player
performance, Linux, Vulkan or Android hardware. The smoke trace verifies
movement and replay completion, not a completed lap. The seven follow-up
issues require measurements before committing to their proposed optimisations.

## Tunnel ray-tracing follow-up

The October 2026 [tunnel investigation](rt-shadows.md#tunnel-performance-investigation-2026-10-25)
measures the receiver shader as the main cost in a paused 16-car tunnel scene.
It removes sunlight queries whose sky-faded contribution is already zero,
keeps the same sample quality and contact shadows, and compares traversal-first
acceleration structures. RT developer overrides are cached on first use and
disabled RT skips unused settings preparation. The linked evidence separates
GPU shadow-pass savings from whole-frame performance and records validation
and hardware limits.

## Gameplay CPU review (2026-10-25)

The review began at `127e9c5`. Two focused changes preserve the existing
features and their defaults:

- Hidden settings refresh uses the same menu-event query as frontend dispatch.
  The query owns controller-profile resolution and both menu bindings. The port
  keeps ownership of refresh timing, explicit page requests and pending edits.
- Fog preparation keeps its sparse authored-word table, with a private bitmap
  of corrected command slots. Non-fog commands consult the table only when their
  own slot has a correction. The index costs 128 KiB, retains no guest pointers,
  and resets with the table on memory changes or loads. Empty-table gameplay
  retains its original early exit. Fog policy, fixed-point scaling, shared-list
  idempotence, address-reuse invalidation and snapshot normalization are unchanged.

The native settings fixture has an opt-in measurement mode:

~~~text
build/lambo_frontend_settings_tests artifacts/settings-benchmark --benchmark
cmake --build build --target lambo_fog_benchmark
build/lambo_fog_benchmark
~~~

The first command compares the old and new hidden-refresh triggers for 10,000
unrelated gameplay keydowns using the production settings schema. The second
fixture submits 20 million non-fog commands with either an empty correction
table or one persistent fog correction. It isolates correction-table lookup
cost, without display-list traversal or rendering. Neither fixture measures
game-wide FPS. For fog comparisons, compile the same benchmark against the
matching `.h` and `.cpp` from `127e9c5`, with the baseline header first on the
include path, and the same compiler and `-O3 -DNDEBUG` options.

Windows measurements used MinGW GCC 15.2.0 and a Ryzen 9 3900X. Compilation
and game runs had stopped; baseline/current fog samples were interleaved.

| Workload | Baseline median (ms) | Current median (ms) |
| --- | --- | --- |
| 20 million non-fog commands, empty table | 73.55 | 69.90 |
| 20 million non-fog commands, custom fog | 119.47 | 72.27 |
| 10,000 unrelated keydowns, settings trigger | 13.32 | 0.024 |

Each median uses three samples. Custom-fog lookup time fell about 40% in this
fixture, or about 47 microseconds per synthetic 20,000-command frame. The
settings comparison performs 10,000 refreshes before and zero after; it does
not measure the controller-profile lookup or menu-opening frames. These are
small isolated CPU savings, not a measured whole-game speedup or a hardware
minimum. Neither change reduces geometry, fog quality, resolution or effects.

Verification on this checkout:

- `./build.ps1 -PreserveSubmodules`: Release build passed with freshly generated
  USA game and RSP output; no generated inputs or dependency pins changed.
- `cmake --build build --target lambo_host_tests lambo_fog_benchmark -j 4`
  and `ctest --test-dir build --output-on-failure`: all 73 CTest checks passed.
  This includes the frontend resolver, fog walk and fresh-process save/load
  regressions. The added index tests cover both end slots, adjacent slots,
  reused commands and reset.
- `python -m unittest discover tests`: 229 tests ran successfully, with ten
  prerequisite skips (four Japanese-ROM checks and six NumPy-dependent shadow
  capture checks).
- `python tools/check_docs.py`, the patch-series check (now `python tools/apply_patches.py`),
  `python tools/check_branch.py --base origin/main --worktree`, and
  `git diff --check`: passed.
- `python tools/run_game_scenario.py scenarios/harness-smoke.json`: headless
  run passed with 600/600 replay frames, 601 swaps, movement and a capture.
- `python tools/run_game_scenario.py scenarios/frontend-rt64-smoke.json`:
  Windows D3D12 on an RTX 3080 passed with 600/600 replay frames and 601 swaps.
  The same scenario with its isolated graphics fixture seeded to
  `fog_scale: 0.5` and `widescreen_fog_match: false` also passed. The runner's
  fixture-staging step supplied these extra fields; the checked-in scenario
  schema does not expose fog controls.
- `python tools/run_game_scenario.py scenarios/repeated-reset.json`: D3D12
  menu/reset acceptance passed, including cancelling a reset and completing two
  resets in the same process. This exercises UI callbacks, not physical inputs.
- Independent standards and behavior reviews found no remaining findings.

ROM-backed checks used the USA input with SHA-256
`CAB2467684A58BC19C787423D704A961AA497629763367D9FE691172DE58591C`.
Generated output, ROM data, profiles and captures remain ignored. Logs and
scenario reports are local under `scratch/` and `artifacts/`. Physical
controller menu navigation, pixel equivalence, a full lap, four-player game
performance, Linux, Vulkan and Android were not verified in this review.

A separate synthetic visibility prototype compared uncached row construction
with validation of every segment's renderability and reuse of an unchanged row.
At 55 segments, one million uncached rows took 149 ms and validation/reuse took
72 ms, with equal checksums. That is about 0.15 versus 0.07 microseconds per
row on this workstation. Later race measurements on all six circuits found the
two passes cost about the same in the game, so no cache was added. That
prototype was not committed; the committed benchmark times a different loop,
so its figures differ. The
[no_lod audit](no_lod_audit.md#14-addendum-2026-10-29-synthesized-row-caching-measured-not-adopted)
records the results and the `lambo_no_lod_row_benchmark` target.

## Android frame pacing (2026-10-26)

The review began at `d1ab307`. It used a Samsung Galaxy Tab S5e (`SM-T720`,
Snapdragon 670, Adreno 615, Android 11) with Mesa Turnip v25.3.0-R11 and the
tester's own graphics settings. The attract race showed 20 frames per second.
The game targets 30, one frame every two vertical retraces (VIs).

The cause was frame pacing, not a lack of CPU or GPU capacity:

- The runtime reported RDP (N64 graphics processor) completion at the first
  retrace after the renderer finished. On hardware the RDP finishes during the
  retrace after submission, so the game starts its next frame two retraces
  later. On the tablet, RT64's display-list processing (`send_dl`) took about
  21 ms of wall time. It finished just after the next retrace, so completion
  waited for a third retrace: 20 frames per second.
- Only about 8 ms of that time was CPU work. The rest was waiting for the CPU:
  about 14 involuntary pre-emptions per frame. The game's boot thread
  (`BootLoadInitialAssets`) polls two message queues without blocking. On
  hardware nothing lower-priority may run there. Natively, the loop occupied a
  whole fast core and competed with the renderer.

Two changes keep the game's timing:

- Patch 0001's `DpCompletionPacer` still never completes a graphics task within
  the retrace that submitted it, so fast machines remain at 30 frames per
  second. Once that retrace has passed, a busy renderer completes within about a
  millisecond of finishing. Only the VI thread signals completion, so it stays
  after its retrace message; external messages from different threads are not
  delivered in order.
- A call at the end of each loop turn (`lambo_main_loop_wait()` in
  [boot_loader.c](../guest/boot_loader.c)) waits up to 1 ms for the next
  external message when both queues are empty. Only an interrupt-style message
  can fill either queue while the boot thread holds the guest CPU.

The idle hook alone made `send_dl` slower: the CPU governor lowered the fast
cores' clock and the renderer moved to the small cores. Pinning the graphics
thread to the fast cores made it worse. The pacing change gave the gain.

| Attract race, original settings | Before | After |
| --- | --- | --- |
| Presented frames per second | 20 | 29.3 to 30.0 |
| Frames taking two VIs | 1 of 105 | 156 of 157 |
| `send_dl` wall time (median) | 21.7 ms | 22.8 ms |
| `send_dl` thread CPU time (median) | 8.3 ms | 13.2 ms |
| Involuntary pre-emptions per `send_dl` (median) | 14 | 1 |
| GPU busy | not recorded | 57% to 77% |

`send_dl` still takes longer than one retrace (16.7 ms). The game reaches 30
frames per second because completion no longer waits for a retrace after the
renderer finishes. Thread CPU time rose because the fast cores now run at a
lower clock.

Measurements used SurfaceFlinger presentation times, temporary log points in
`events.cpp`, `simpleperf` and `atrace`. The log points are not committed.
The second attract track measured 29.3 frames per second; 16 of 127 frames took
three VIs. The GPU was then about 75% busy.

RT64 CPU time in `send_dl` on the tablet, from `simpleperf`:

| Work | Share of `send_dl` |
| --- | --- |
| Framebuffer synchronisation (`fullSync`) | 56% |
| TMEM loads replayed per draw (`loadBlockOperation`) | 19.6% |
| TMEM hashing (XXH3) | 11% |
| Triangle and vertex processing | about 15% |

A word-at-a-time TMEM (texture memory) copy for aligned, non-RGBA32, non-TLUT
loads matched the byte loop on 4,194,304 cases. It ran 2.4 times faster on the
tablet's Cortex-A75 in an isolated benchmark. It was not applied during this
audit; [patch 0063](#rt64-display-list-cpu-cost-2026-11-14) now applies it with
broader equivalence checks. Texture hashes define texture-pack identity, so a
hashing change must keep every value.

Verification on this checkout:

- Unit tests failed before the changes and passed after:
  `lambo_dp_completion_pacing` covers early, late and repeated completion;
  `lambo_main_loop_idle` covers both queues and the empty-queue wait.
- `./build.ps1` from reset submodules: Release build passed with the
  regenerated patch 0001 and freshly generated USA output. `ctest --test-dir
  build`: all 75 checks passed.
- `python -m unittest discover tests`: 236 tests ran successfully, with four
  Japanese-ROM skips. `python tools/check_docs.py`,
  the patch-series check (now `python tools/apply_patches.py`),
  `python tools/check_branch.py --base origin/main --worktree` and
  `git diff --check`: passed.
- Desktop pacing is unchanged. `harness-smoke.json` passed with 1257 VIs for
  601 swaps, and `frontend-rt64-smoke.json` (D3D12) with 1246 VIs for 601
  swaps. Both match earlier runs at two VIs per frame.
- `scripts/build_android.py` from reset submodules built a debug APK without
  the log points. On the tablet the attract race presented 29.5 frames per
  second with the GPU 67% to 74% busy. A screenshot showed it rendering
  correctly.

Not verified: a full 16-car player race, four-player performance, other
Android devices, Linux and a measured energy saving. The Japanese
configuration's USA-input digest was updated with the generator's digest
function, because the Japanese ROM was not available. Hooks are not carried to
the Japanese configuration, so no other generated line changes.

## RT64 display-list CPU cost (2026-11-14)

[Issue 425](https://github.com/alondero/automobililamborghini-recomp/issues/425)
applies the aligned TMEM copy as patch 0063. It requires four-byte-aligned
RDRAM and eight-byte-aligned TMEM addresses. Other loads use the pinned byte
loop. The copy reverses each RDRAM four-byte group and retains TMEM's odd-row
swap. Load stepping, DXT, wrapping, RGBA32 and palette handling are unchanged.

The ROM-free fixture compares 50,331,648 word cases, 24,592 successive load
sequences and 368,880 texture hashes across all published versions (1-5).
It passed on Windows x64 with MinGW GCC 15.2.0 and on the SM-T720 with NDK
28.2 Clang 19, ARM64, `-O3`. The tablet's isolated 100,000-load benchmark,
pinned to CPU 7, measured median byte/aligned times of 244.859/109.038 ms
across three interleaved pairs, a 2.25x copy speedup. This is not a game FPS
measurement. The fixture and cross-compile instructions are in
[Testing](testing.md#test-layers).

The [retained device results](evidence/rt64-send-dl-sm-t720.json) record the
settings, commands, local log/capture paths, run order, sampling intervals
and individual run medians. Android
11 used Mesa Turnip v25.3.0-R11 and a 2560x1438 surface. Fixed 2x vertical
resolution produced an 855x480 expanded-aspect target; requested MSAA2X fell
back to one sample. There were no packs, weather or RT shadows. Each build
ran in the same private benchmark Java shell, leaving player saves untouched.
Both native libraries came from the same freshly generated USA build, NDK
28.2 Clang 19.0.1 Release, differing only in the aligned copy.

Each case runs three times per build. Time trial uses
byte/aligned/aligned/byte/byte/aligned order; attract uses
byte/aligned/byte/byte/aligned/aligned after repeating an attempt interrupted
by Android's APK-submission prompt before any display list. Time trial uses
`recordings/circuit-1-time-trial-car-0.jsonl`, warp
`1:3:0:1`, mode 0. The compared interval is replay updates 240-1440 inclusive;
timing excludes the beginning and end of the 1526-update recording. Attract sampling uses
display lists 800-1400 in the first race, after title/menu warm-up. CPU time
uses `CLOCK_THREAD_CPUTIME_ID`; wall time includes GPU waits and scheduling.
Temporary phase probes are identical in both builds and removed from the
production APK. Hash-detail collection and `simpleperf` run separately.

Medians of the three run medians, milliseconds except FPS:

| Metric | Trial byte | Trial aligned | Attract byte | Attract aligned |
| --- | ---: | ---: | ---: | ---: |
| `send_dl` thread CPU | 14.35 | 12.67 | 14.06 | 12.42 |
| `send_dl` wall | 23.72 | 22.56 | 23.69 | 22.05 |
| Block-copy wall | 3.28 | 1.48 | 3.50 | 1.50 |
| `fullSync` thread CPU, inclusive | 10.79 | 9.03 | 10.01 | 8.24 |
| TMEM-hash wall | 1.96 | 1.92 | 1.88 | 1.76 |
| Graphics-fence wait wall | 7.98 | 8.92 | 7.52 | 8.37 |
| `workload_ms` | 26.1 | 27.6 | 24.3 | 25.7 |
| Presented FPS | 40.4 | 41.5 | 41.5 | 43.1 |
| Game FPS | 28.8 | 29.6 | 28.1 | 28.6 |

The CPU reduction is 11.7% in each case. Trial CPU run medians range from
14.29-14.37 ms before and 12.49-12.71 ms after; attract from 13.89-14.12 ms
before and 12.32-12.44 ms after. Phase timers overlap and cannot be added.
`workload_ms` and FPS use complete five-second render-cost windows inside
the selected interval. These are successful RT64 swapchain presentations,
including interpolation, rather than physical scanout measurements. FPS
ranges overlap: trial 40.4-40.5 before versus 40.4-41.6 after; attract
40.7-42.0 before versus 40.6-43.6 after. The workload timer and fence wait
did not improve; this establishes a display-list CPU saving, not a general
FPS speedup. All 6,005 compared trial-update hash counts/digests across the
six measured runs matched the first byte-loop run.

Profiling findings:

- `fullSync` is an inclusive function, containing load replay, hashing, native
  framebuffer rendering and guest-RAM readback. A 12-second `simpleperf`
  capture recorded 12,684 samples with none lost. On the graphics thread,
  `send_dl` accounted for 88.17%, `fullSync` 65.93%, block loads 27.10% and
  `TMEMHasher::hash` 10.62%; these shares overlap. The diagnostic saw one
  `fullSync` and one graphics-worker fence wait per sampled display list.
  The default `renderToRAM=true` path waits before `copyNativeToRAM`; removing
  that wait would change guest-memory visibility. No redundant barrier was
  identified, and synchronization is unchanged.
- The two diagnostic launches compared 716,066 normal texture hashes over
  1,326 common replay updates. Every update had the same hash count and
  rolling output digest. Of those hashes, 562,676 repeated an output value
  within the update, but no identical request repeated without an intervening
  TMEM load. A cache based only on a texture address or tile descriptor would
  need additional validation of the bytes and palette. Hashing already uses
  xxHash's inline implementation. The algorithm, version and uploads remain
  unchanged.

The fixture proves byte equality against the pinned loader; the game digest
check covers the observed hash stream. Neither establishes every game's
behavior or a safe general hash cache. Other devices, texture packs, weather,
multiplayer, energy use and desktop game rendering were not measured here.

Final verification used the production native library without timing probes
in the private Java shell. It completed all 1,526 replay updates with exit
code 0, 1,526 guest frames verified, 1,527 swaps, 3,451 VIs and final state 8.
The captured race frame was visually inspected on the tablet. The supported
Android script built and packaged the production APK. The host Python suite
ran 427 tests successfully, with 10 skips. The patch-series, documentation,
branch-whitespace checks and independent standards/spec reviews passed.

## Android render cost (2026-10-29)

[Issue 374](https://github.com/alondero/automobililamborghini-recomp/issues/374)
measured the default Android settings on a Snapdragon 865 phone (Adreno 650,
2400x1080, 60 Hz) during the attract race. Device, drivers, method and every
run are in [Android render cost](ANDROID.md#render-cost-and-automatic-resolution).
The default (Auto resolution, MSAA2X, display-rate presentation) showed 30
frames per second instead of 60. With the system driver the game also slowed
to about 29 frames per second.

The bottlenecks, largest first:

| Cost | Evidence | Change |
| --- | --- | --- |
| Internal resolution | Auto selected 5x (2903x1200). GPU time grows with pixels: 13.4 ms per frame with Turnip, 17.7 ms with the system driver. Two must fit in each 33 ms game frame at 60 Hz. | Patch 0059: an Android pixel-rate budget selects 3x at 60 Hz. |
| Frame matching on the CPU | 12.8 ms of every game frame at any resolution, only when interpolating. `simpleperf` put 85% of the RT64 workload thread in `GameFrame::matchScene`, about half of it in Android's allocator. | Patch 0060 reuses sorted vectors; matching takes about 3.5 ms. |
| MSAA2X | About a fifth of GPU time at 5x. | None. Within the budget it no longer decides the frame rate. |
| Driver | The system driver needed about 35% more GPU time than Turnip. | None. |

With both changes the default presented 59.8 frames per second with Turnip
and 59.5 with the system driver, holding the game at 30. Patch 0058 records
these numbers in `native.log` so player reports carry them.

Remaining opportunities:

- The fixed budget does not adapt to slower GPUs or to thermal throttling.
  [Issue 268](https://github.com/alondero/automobililamborghini-recomp/issues/268)
  remains the frame-time-driven design, and the render-cost line gives it
  inputs.
- RT64 renders each interpolated frame and then waits for that frame's GPU
  work before starting the next (`execute` then `wait`). Overlapping CPU
  recording with GPU work could add headroom; this is not measured
  ([issue 377](https://github.com/alondero/automobililamborghini-recomp/issues/377)).
- Matching compared every pair of calls with equal hashes, which grows
  quadratically with repeated geometry. Patch 0061 joins call keys instead;
  see [frame matching pairs](#frame-matching-pairs-2026-10-29)
  ([issue 378](https://github.com/alondero/automobililamborghini-recomp/issues/378)).
- 120 Hz panels, player races, split screen and the touch overlay are not
  measured yet
  ([issue 379](https://github.com/alondero/automobililamborghini-recomp/issues/379)).

## Frame matching pairs (2026-10-29)

[Issue 378](https://github.com/alondero/automobililamborghini-recomp/issues/378)
asked where the remaining matching time goes. When RT64 interpolates, it pairs
each draw call with every previous call of equal hash. The hash covers the
combiner, other modes, geometry mode, triangle count and matrix IDs, so
repeated geometry shares one.

An uncommitted profiling build timed each matching stage and counted the
equal-hash groups. It also hashed every transform, tile and look-at match of
each game frame. Runs used the time-trial recordings in `scenarios/` in a
window instead of headless, because headless runs skip RT64. Two runs of the
same scenario gave the same match hash on every compared frame, so the hash
compares builds frame by frame.

The largest group was the same on every track: 224 current and 224 previous
calls of two triangles under one world matrix, with six to eight textures, in
the perspective scene. They are the sky panorama's strips, identified on
2026-12-17; see [sky panorama texture loads](#sky-panorama-texture-loads-2026-12-17). The 50,000 call
pairs gave only 24 to 65 distinct transform pairs. The pairing loop and the
sort that removes duplicates took 92% to 94% of matching (97% in split screen). Two-player split
screen doubled the group to 448 calls, about 200,000 pairs.

Patch 0061 makes each call add keys that hold only what decides its check
pairs. Equal keys merge, and the keys of each hash are joined. The check
pairs, and so every match, are unchanged. Medians per game frame on an AMD
Ryzen 9 3900X with D3D12, about 1,450 game frames per run:

| Scenario | Calls paired (largest group) | Before (ms) | After (ms) | Distinct tile pairs |
| --- | --- | --- | --- | --- |
| Time trial, circuit 1 | 50,693 (224x224) | 1.92 | 0.50 | 6,948 |
| Time trial, circuit 2 | 50,562 (224x224) | 1.59 | 0.50 | 6,987 |
| Time trial, circuit 3 | 51,531 (224x224) | 1.97 | 0.61 | 9,617 |
| Time trial, circuit 4 | 50,455 (224x224) | 2.07 | 0.44 | 6,811 |
| Time trial, circuit 5 | 50,569 (224x224) | 1.93 | 0.46 | 6,845 |
| Time trial, circuit 6 | 50,574 (224x224) | 1.77 | 0.60 | 7,272 |
| Single race, circuit 1 | 50,851 (224x224) | 1.98 | 0.52 | 7,069 |
| Single race, circuit 5 | 50,726 (224x224) | 1.92 | 0.64 | 7,041 |
| Two-player race, circuit 4 | 202,254 (448x448) | 7.51 | 1.38 | 24,839 |

Times are the sum of the matching stages; the counting itself is excluded.
Every compared frame of all nine runs had the same match hash before and
after, about 13,200 frames.

Not measured yet: `match_ms` on the Adreno 650 phone. Debug APKs with and
without patch 0061 were built for that comparison but not run, because the
phone was locked.

Most of the remaining time sorts the tile pairs. They are distinct: calls of
equal hash and texture still pair with each other. Matching each current tile
to its first compatible previous tile without listing every pair could remove
that cost, but it would rewrite RT64's tile matching loop. That is not done.

```sh
python -m unittest tests.test_rt64_frame_matching -v
```

## Sky panorama texture loads (2026-12-17)

The 224-call group in [frame matching pairs](#frame-matching-pairs-2026-10-29)
is the sky panorama. The port replaces the game's six sky quads with 16 strips
per tile (`lambo_sky_extend_panorama` in `src/lambo_sky_widescreen.cpp`). Each
strip loaded its own 4 KiB texture, so RT64 started a new two-triangle call for
every strip. About 28 strips of each texture are visible per view. Matching
pairs every call with each previous call of equal hash, and calls with the same
texture also form tile pairs. That predicts 8 x 28 x 28 = 6,272 tile pairs in
one view and 8 x 56 x 56 = 25,088 in two, against 6,948 and 24,839 measured.
The headless renderer keeps the stock sky, so display-list dumps did not show it.

A strip now loads its texture only when it differs from the previous strip's.
Strip order, vertices, vertex-cache slots and triangles are unchanged. Guest
logic is not involved: the game's own sky emitter and every guest thread were
already a small share of the frame.

### Behavior reference

This is how the change was checked. The sky has since become a
[ring](sky-panorama.md) with other geometry, so the frozen producer is gone and
`lambo_sky_panorama` still checks one load per run of slices.

`tests/sky_reference.h` froze the per-strip producer at 68c10ec. The test
decoded both lists into triangles. Each carried its vertices and the texture
memory, tile and other-mode state it draws with. Day, night and storm skies
had to match exactly on all six circuits, four viewports, two aspects, two
fields of view, two vertical offsets and many phases. Every texture had to load
once per run of strips. Across the grid, day loads fall from 2,454,836 to
178,444 (92.7%) and night loads from 6,137,090 to 3,134,910 (48.9%). Night
textures change every two strips.

### Desktop A/B

Thresholds were set before the change: 4P matching at least 60% lower with
no overlap between runs, 4P workload at least 3 ms lower, no regression above
5% in frame, GPU or presentation time, and no 1P regression.

Windows 11, Ryzen 9 3900X, RTX 3080, Direct3D 12, a 1280x720 window at
120 Hz, Original 2x (853x480 internal), no MSAA, Display rate, Expand,
no-LOD, draw distance 1.5, default sky and fog matching, no packs, mods or
ray tracing. Input was `recordings/circuit-1-time-trial-car-0.jsonl`: 4P
`1:3:0:4` mode 2 and 1P `1:1:0:1` mode 0, 1,526 updates. Both executables
came from one checkout and differ only in this producer. SHA-256:
baseline `B0E66AAC9245F86CBE06AE1A14D54CFED2776D7CB7B7EE422697EAE15559ABB2`,
candidate `B36ADDE85C68695DD2E09C2BC6AC40A637657569D220055E2ADF4C1F590C1BED`.
Each variant had one discarded warmup run. A run's value is the median of its
five-second `[render-cost]` windows, excluding the first and last. Other work
used 40% to 80% of the CPU throughout, so ranges are wide.

Primary 4P series, interleaved ABBAABBAAB then BAABBAABBAAB:

| Median per run (range) | Baseline, 11 runs | Candidate, 9 runs |
| --- | --- | --- |
| `match_ms` per update | 6.20 (5.55-6.90) | 0.60 (0.60-0.70) |
| `setup_ms` per update | 6.35 (5.65-7.10) | 0.70 (0.65-0.80) |
| `workload_ms` per update | 15.25 (14.40-17.70) | 7.70 (7.10-8.30) |
| `frame_ms` per presentation | 2.30 (2.15-2.75) | 1.75 (1.60-1.95) |
| `gpu_ms` | 0.30 (0.20-0.50) | 0.30 (0.20-0.30) |
| Presentations/s | 119.6 | 119.35 |
| Updates/s | 30.0 | 30.0 |

Matching fell 90%, and workload fell 7.55 ms per update. Removing the 4P sky
entirely (`widescreen_sky_match=false`) in an earlier pilot gave 0.5 ms
matching and 7.6 ms workload. Batching therefore recovers nearly all of the
sky's renderer cost while keeping the sky. Five confirmatory 4P pairs gave
5.60 to 0.50 ms matching and 13.80 to 7.65 ms workload. In 1P (eight runs
each), matching fell from 0.50 to 0.18 ms and workload from 6.25 to 5.50 ms.
Frame, GPU and presentation times did not regress. GPU time is reported in
0.1 ms steps and did not change measurably. The desktop already updates at
30 Hz, so these are CPU savings, not a faster game.

### Stability and open checks

Excluding warmups, 54 of 57 candidate runs and all 48 baseline runs
completed the replay. Two 4P candidate runs stopped presenting after 293 and
496 updates, and one 1P candidate run aborted with an uncaught
`std::bad_alloc`. They were candidate runs 1, 3 and 14, within 33 minutes
of each other. The next 43 candidate runs completed: eight under a debugger
that caught no exception, and 24 in a soak that ran baseline and candidate at
the same time. At the early rate of 3 in 14, 43 clean runs in a row would
occur about once in 32,000 tries, so the failures are tied to that period
rather than to every run of the binary. If unrelated to the binary, all
three would fall on the candidate about 16% of the time, so the data does
not rule the change out either. No mechanism links the change to an
allocation, and the cause is not established. The soak repeated the 4P
result under the doubled load: matching 6.12 to 0.60 ms and workload 13.95
to 6.35 ms per update.

Per-run results, outcomes and binary identities are in
[`evidence/sky-panorama-batching-2026-12-17.json`](evidence/sky-panorama-batching-2026-12-17.json).

Capture checks used `rt_render_capture` on the stationary and sky-turning 1P
replays (tasks 60, 300, 420 and 540). Three baseline runs were byte-identical.
Candidate geometry matched at every task, and its presented images matched
except for one run, which differed by 1 to 4 levels on 21 tree and verge
pixels of task 60. Two repeat runs of the same candidate matched the baseline
exactly there. The capture tool rejects split-screen frames for both
binaries, so 4P was not compared pixel by pixel.

Not measured yet: the SM-T720 4P gates of
[issue 429](https://github.com/alondero/automobililamborghini-recomp/issues/429).
No Android device was connected.

## Rain geometry cache (2026-11-09)

Issue #397. Wet races rebuilt rain geometry for every visible segment record
on every frame. The producers now cache it per record and epoch; the lifecycle
and invalidation rule are in [Rain rendering](rain.md#cache-lifecycle). Output
is unchanged: tests compare it byte for byte with the frozen `e053389` copy.

`lambo_rain_benchmark` ([Testing](testing.md)) drives 25 synthetic segments
through the producer hooks: road, camera and publication for one task. To
measure an older revision with the same workload, compile the benchmark with
`-DLAMBO_RAIN_BENCH_PRODUCERS_ONLY` against that revision's `src/lambo_rain.h`,
`src/lambo_rain.cpp` and `src/lambo_rain_runtime.cpp`, with those files first
on the include path. Medians of three interleaved runs, MinGW GCC 15.2.0
`-O2 -DNDEBUG`, Ryzen 9 3900X, other work running:

| Producers, 25 segments | e053389 per task (Âµs) | Cached per task (Âµs) | e053389 allocations | Cached allocations |
| --- | ---: | ---: | ---: | ---: |
| 36 faces, Retro, 1P | 447 | 1.2 | 957 | 0 |
| 36 faces, Modern, 1P | 3649 | 182 | 1139 | 0 |
| 36 faces, Modern, 4P | 2857 | 158 | 1192 | 0 |
| 120 faces, Retro, 4P | 1765 | 2.8 | 1171 | 0 |
| 120 faces, Modern, 1P | 9899 | 1251 | 1298 | 0 |
| 120 faces, Modern, 4P | 10210 | 1345 | 1360 | 0 |

The cached figures are steady frames. The frame that first sees a segment
still builds it, at about the old per-frame cost for that segment. Modern
frames keep rewriting ripple vertices; that work, plus scattered guest writes,
is most of the remaining cost. These are synthetic CPU measurements, not a
game FPS claim.
## Modern camera rain triangles (2026-11-09)

Modern camera rain changed from sub-pixel rectangles to triangles; see
[Rain rendering](rain.md#camera-rain). One run of `lambo_rain_benchmark` on the
same machine after the change, producers per task, steady frames:

| Producers, 25 segments | Steady per task (Âµs) | Steady allocations |
| --- | ---: | ---: |
| 36 faces, Modern, 1P | 108 | 0 |
| 36 faces, Modern, 4P | 121 | 0 |
| 120 faces, Modern, 1P | 794 | 0 |
| 120 faces, Modern, 4P | 623 | 0 |

These figures are in the range of the cached figures above. That was one run
with other work on the machine, so it shows no measurable regression and makes
no speed-up claim. Retro output is unchanged.

Issue #410 made the streaks a drop volume that follows each view's car (see
[Rain rendering](rain.md#streaks-follow-the-car)). One later run on the same
machine, with the benchmark's views at rest:

| Producers, 25 segments | Steady per task (Âµs) | Steady allocations |
| --- | ---: | ---: |
| 36 faces, Modern, 1P | 105 | 0 |
| 36 faces, Modern, 4P | 112 | 0 |
| 120 faces, Modern, 1P | 430 | 0 |
| 120 faces, Modern, 4P | 523 | 0 |

These are in the same range, so the volume adds no measurable cost.

## Rain road buffer memory (2026-11-09)

Issue #398. Each road buffer was allocated at the 12,000-vertex worst case,
320,256 bytes, however small the mesh. Buffers now match their mesh and belong
to a record, not to a position in the frame; see
[Rain rendering](rain.md#road-buffers).

The benchmark prints the live guest heap held by road buffers after 25 synthetic
segments, for both task slots (same build and machine as above; one run, the
figure does not vary):

| 25 segments | Old fixed size (computed) | Exact size (measured) |
| --- | ---: | ---: |
| 36 faces, Retro | 15,631 KiB | 277 KiB |
| 36 faces, Modern | 15,631 KiB | 3,781 KiB |
| 120 faces, Retro | 15,631 KiB | 853 KiB |
| 120 faces, Modern | 15,631 KiB | 11,240 KiB |

The old figure is 25 x 2 x 320,256 bytes, taken from the constants, not from a
run of the old code. Retro meshes are small. Modern ripples multiply the vertex
count, and a 120-face segment holds far more of them. These are synthetic
segments, not an in-game working set. The counters report requested bytes.
The heap may round blocks up; that was not measured.

## Performance batch follow-up (2026-11-10)

This completes the remaining native work from [issue 404](https://github.com/alondero/automobililamborghini-recomp/issues/404).
The geometry cache and exact road buffers (#397/#398), narrower UI/audio locks
(#401), asynchronous savestates/background symbols and batched Pak storage
(#402) were already present at `49b1d18`. The geometry and memory measurements
above remain their evidence; this follow-up does not reattribute those savings.

Sky generation now fills one requested 4 KiB tile instead of all 16. The
producer still owns a stable 64 KiB allocation per style/circuit. See
[Rain rendering](rain.md#sky-tiles-and-aspect-sampling) for the lifecycle and
pixel comparisons. Dry rain hooks perform zero aspect queries; Wet rain makes
one query per native task, shared by all rain producers. The real renderer
shares that snapshot with the sky and HUD helpers under one configuration lock.

Replay's per-VI exit query and unconfigured input path no longer take the
state mutex. Configured recording/playback still stages and verifies every
frame under that mutex; `Status` retains a coherent locked copy. Harness
probes publish relaxed diagnostic fields from the VI thread. Those snapshots
may mix adjacent samples and must not drive gameplay.

Input-probe and minimap-outline overrides are sampled once; RT capture mode is
sampled when its producer is constructed, and the capture destination on first
use. Debug-disabled RT shadow paths skip diagnostic strings and cost vectors.
Visible settings skip the schema walk until a config/cheat/name revision changes,
a page opens, or a confirmation edit needs refresh. Apply/Discard retains a
final refresh for changes deferred during editing.

The per-pump `window_size()`/`current_graphics()` coalescing from #403 is
explicitly deferred to [issue 265](https://github.com/alondero/automobililamborghini-recomp/issues/265).
The graphics snapshot still relies on the frontend lock. A revision is only
a change notification and cannot make an unlocked copy safe; this batch does
not change that ownership model.

Measurements on Windows, MinGW GCC 15.2.0, Ryzen 9 3900X, with other work
running. The extended `lambo_rain_benchmark` times the first requested sky tile
and the remaining 15 separately. The baseline is `49b1d18`'s rain header and
sources built with `-O2 -DNDEBUG -DLAMBO_RAIN_BENCH_PRODUCERS_ONLY` against the
same benchmark; the new CMake benchmark also uses `-O2`. Values are medians of
18 samples per style (all six circuits, three interleaved before/after runs).

| Sky style | Before: first request (us) | After: first request (us) | After: remaining 15 (us) |
| --- | ---: | ---: | ---: |
| Retro | 3367 | 155 | 2456 |
| Modern | 2523 | 170 | 2758 |

The old first request generated all 16 tiles; its remaining requests cost
under one microsecond in total. Lazy generation distributes that work rather
than eliminating it. Noise between runs means the combined figures do not
establish a reduction in total sky-generation time.

`lambo_frontend_settings_tests build/settings-benchmark --benchmark` compared
10,000 forced schema refreshes with 10,000 unchanged visible refreshes in one
run: 16.08 ms versus 0.189 ms. This measures schema work, not menu rendering.
The producer test's stub counts zero aspect queries from Dry rain hooks and
at most one for a Wet task; the renderer's shared snapshot bounds its lock to
one per task. No lock-wait time or worst audio-pump duration was measured here.

The existing asynchronous savestate test, using synthetic RAM, reported
1,056 us to copy 8,536,064 bytes and a separate 5,038 us worker write in one
run. It parks the writer before opening the file, mutates live RAM while the
save is queued, and then loads the original image successfully. The timing
excludes that test gate. No pre-async disk-time comparison was run. The Pak
burst test confirms one full-image copy for 1,024 block writes: 32 KiB copied,
versus the source-derived pre-#402 bound of 32 MiB. Formats and atomic replace
remain covered by the existing tests.

Verification: the Windows Release game build and 25 focused CTests passed
(rain, replay, audio, sky, frontend, input, config, RT, saves and crash symbols).
Python discovery passed 423 tests with 24 skips. The headless
`harness-smoke` and D3D12 `frontend-rt64-smoke` both verified 600/600 input frames,
601 dispatcher ticks and the `replay_complete` terminal reason. The headless
baseline executable from `49b1d18` had the same replay counts and terminal
reason. VI counts vary with scheduling and are not a replay clock. ROM-backed
smokes used the USA ROM, SHA-256
`cab2467684a58bc19c787423d704a961aa497629763367d9fe691172de58591c`.

Validation limitations: no in-game FPS, low-end hardware, Android or four-player
frame-time measurement. The frozen producer tests compare road display-list
words and vertices for Retro/Modern, 1P/4P, both task slots and invalidations;
the sky tests compare every tile pixel. These are synthetic host inputs, not a
fixed Wet game replay. A recorded Wet replay display-list comparison remains
deferred until a reproducible weather-mod replay fixture is available. Smoke
scenarios use the supported USA ROM; they do not establish rain visual parity.

## Per-frame mutex avoidance (2026-11-10)

Issue #399. Rain now rejects disabled visuals before querying the renderer.
Rain, sky and HUD share a lazy aspect snapshot for each guest graphics-task
build. It is reset at both USA builder-entry hooks through `lambo_rain_frame`,
so swap-chain dimensions, aspect mode/target and HUD ratio changes are read at
the next build. No renderer publication/update paths need extra invalidation.
The RT64 configuration mutex remains the authority for the first read.

The native rain fixture counts presenter reads with a stand-in reader using
the production cache. Counts below cover the frame hook, four views of four
segment records and four camera hooks, with logging disabled and no sky slices:

| Configuration queries per task | Before (source count) | After (host fixture) |
| --- | ---: | ---: |
| Dry or visual Off | 21 | 0 |
| Wet, Retro or Modern | 25 | 1 |

The Wet fixture makes 21 cached helper calls; cameras reuse the aspect from
their settings check. Additional sky slices and HUD queries reuse the same
snapshot. These are query counts, not measured lock waits or a frame-time claim.

Replay's `should_exit` changes from one mutex acquisition per VI to zero,
including failure before configuration and completion with exit-on-end off.
Unconfigured physical throttle/brake updates and playback queries avoid the
replay mutex. Configured frame verification and `Status` remain serialized.
Harness VI sampling, counter reads and snapshots use relaxed atomic fields;
concurrent diagnostic snapshots may span VIs. The result schema is unchanged.

Validation on Windows, MinGW GCC 15.2.0, Release: the focused native rain,
replay, sky and harness tests pass. Headless `harness-smoke` before and after
consumed and verified 600/600 frames, reported `replay_complete`, produced a
capture and observed 601 swaps. VI counts were 1249 and 1247 respectively;
these are wall-clock samples and are not a replay frame clock. The changed
production objects were rebuilt and linked with unchanged objects from the
matching `49b1d18` build; ROM-derived output was reused without edits.
Interactive resize/backend checks and contention timing were not run.

## Game thread and producer hooks (2026-11-14)

Status: bounded Windows and Android measurements for
[issue 426](https://github.com/alondero/automobililamborghini-recomp/issues/426).
The [retained evidence](evidence/game-thread-profile-426.json) records binary
identity, settings, CPU counters, sampled task timings and renderer reports.
This is a profiling experiment, not an optimization or an A/B speedup claim.

The workloads use `recordings/circuit-1-time-trial-car-0.jsonl`: the time-trial
scenario's `1:1:0:1` warp, mode 0, and a `1:3:0:4` warp, mode 2. Only player one
consumes the recording in four-player mode. Both runs consumed and verified
all 1,526 updates, reached state 8 and produced 1,527 swaps. This verifies
movement and input consumption, not a completed lap or four human inputs.
Both use fixed 2x, no MSAA, display-rate interpolation, expanded geometry,
1.5x draw distance, default fog/HUD policies, and no packs, mods, weather or RT.

Windows used a Ryzen 9 3900X, RTX 3080, D3D12, a 1280x720 window on a 120 Hz
display, and MinGW GCC 15.2.0 Release (`-O3 -DNDEBUG`). Aspect expansion made
the internal image 853x480. The reused November 10 executable has a 0.10.3
CMake cache; its source reference is `8d208f2`. Current `37d6df6` changes that
reference's CMake version and documentation/packaging, with no gameplay or
hook source changes. The executable does not embed an exact source revision.
Background desktop work was not controlled. These are not isolated
workstation measurements or a low-end hardware specification.

WPR's `CPU.Verbose.File` profile failed with `0xc5585011`: this session could
not enable the system profiling policy. The fallback read `GetThreadTimes`
over 15 seconds, starting ten seconds after the first prepared task. A
temporary sampler also suspended each named guest thread, read its RIP with
`GetThreadContext`, resumed it immediately and waited 2 ms with a 1 ms timer
resolution. Toolhelp module bases relocated the executable's symbols. This
is an intrusive wall-clock sampler, not ETW or an on-CPU sample distribution.
More than 99% of the samples landed outside the executable. The evidence
retains per-thread counts, missing samples, API failures and symbol bins;
outside-image samples are not classified as idle or on-CPU. No fine hook
ranking is inferred from the small executable counts. CPU-counter intervals
include enumeration/logging and are reported separately (15.03–15.08 s).

| Windows workload | Busiest guest CPU / ~15 s | All seven guest threads / ~15 s | Prepare median / maximum (µs/task) | Game FPS |
| --- | --- | --- | --- | --- |
| 1P time trial | 0.469 s | 1.000 s | 30.7 / 50.8 | 29.9–30.2 |
| 4P split screen | 0.594 s | 1.109 s | 149.7 / 192.6 | 30.0 |

The prepare columns contain seven diagnostic samples per run wholly inside
the capture interval, with 2,370–4,540 commands in 1P and 14,348–15,800 in 4P.
The existing probe times the HUD/fog walk and rain publication after task
validation, before log formatting. It samples the first twelve tasks, then
every sixtieth task. The table excludes startup; its maximum is a sampled
maximum, not a worst-case bound on every task. Warm renderer reports averaged
1.0–1.3 ms per rendered frame in 1P and 1.7–2.2 ms in 4P, with GPU averages of
0.1 and 0.2–0.5 ms respectively. Matching averaged 0.5–0.6 and 5.1–6.1 ms per game
workload. Those wall times include renderer waits and are not guest CPU time.
The separate SP Task thread used 0.219 s and 0.172 s of CPU over the same ~15 s
windows; these are thread totals, not exclusive `aspMain` timings. The Gfx
thread used 1.172 s and 3.813 s respectively. Its work is distinct from the
guest producer hooks and from RT64's matching/render threads.

These Windows samples satisfy the issue's sub-500 µs/task check and show guest
CPU headroom at the game's 30 Hz target. They do not justify a guest-source
replacement, skipping the F3DEX walk, or caching draw-distance writes across
configuration and save-state changes.

The retained Windows runner and sampler reproduce the isolated fixture and
15-second window (MinGW x64, from the repository root):

~~~powershell
New-Item -ItemType Directory -Force artifacts/game-thread-profile | Out-Null
g++ -O2 -std=c++20 tools/sample_game_threads_windows.cpp -lwinmm -o artifacts/game-thread-profile/sample.exe
python tools/profile_game_threads_windows.py --exe build/lamborghini_modern.exe --sampler artifacts/game-thread-profile/sample.exe --workload both
~~~

The runner waits for the first prepared task, excludes another ten seconds,
then records both workloads separately. It retains CPU counters, raw RIPs,
module bases, sampler failures, logs and the harness result under `artifacts/`.

### Android follow-up after the display-list optimization

The Android experiment used `27c52ad`, after the RT64 TMEM copy change in
PR 428. The supported Android script freshly generated the USA game/RSP
output and built and packaged ARM64 Release with NDK 28.2.13676358, Clang
19.0.1. A separate debug Java shell loaded the production native library;
no native timing probes or optimization were added. Its unstripped symbols
and installed stripped library share ELF build ID
`af3b601ac389749449e3fde8f58cf5c40041e278`. The evidence records both SHA-256
identities separately from the published Windows build.

The SM-T720 ran Android 11 with Adreno 615 and Turnip v25.3.0-R11
(`0x6402063`), Vulkan, a 2560x1600 surface at 60 Hz and a 768x480 internal
image. Settings match the Windows policies above; Android uses fullscreen.
Only the isolated `profile426` application was changed. Its existing ROM,
assets and driver selection were reused. The player's normal application,
controls and saves were untouched. Launcher import and driver ZIP import
were not tested.

Each run excluded at least ten seconds after replay started in state 8.
`simpleperf` sampled process-wide user CPU with `cpu-clock:u`, 1000 Hz and
16 KiB DWARF stacks for 15 seconds. The final 1P/4P recordings lasted
15.0015/14.9906 seconds and contained 12,287/17,561 samples, with zero lost
samples and zero truncated stack samples. Foreground checks stayed on the
profiling activity through recording and replay completion. Both runs
consumed and verified all 1,526 updates, produced 1,527 swaps and ended in
state 8; their VI counts were 3,432 and 5,547. The 30,000-VI safety bound
did not truncate either replay. Four-player mode still replays only port 0.

| Android workload | Busiest guest user CPU / ~15 s | All named guest user CPU / ~15 s | Prepare median / sampled maximum (µs/task) | Interior prepare samples |
| --- | ---: | ---: | ---: | ---: |
| 1P time trial | 0.959 s | 1.561 s | 159.4 / 262.1 | 6 |
| 4P split screen | 1.084 s | 1.555 s | 784.0 / 1,128.6 | 4 |

These CPU values sum sampled event periods, not wall time or kernel time.
The busiest thread is `Game Thread 3` (TIDs 9591 and 13202); another thread
has the same name, so the evidence keeps TIDs. Independent `/proc` user/kernel
counters span 19.77/19.94 seconds, including enumeration, ADB and symbol
processing. They are not a second measurement of the exact 15-second window.
The tablet was USB powered, initially at 100% battery and 26°C. Frequency,
governor, background services and thermal variation were not controlled.
Profiling and foreground polling add overhead; no unprofiled speedup is claimed.

`func_8000A6C0`, the viewport/world builder, was the largest sampled generated
function on the main guest thread: 86/144 ms of self user CPU in 1P/4P.
The next such function there was `func_80084E10` at 47 ms in 1P and
`func_8007F830` at 31 ms in 4P. These are symbol attributions, not newly
recovered function semantics. The audio guest thread also spent 162/117 ms
in SDL resampling. The separate SP Task thread used 920/663 ms of sampled
user CPU, including 881/629 ms in generated `aspMain` itself. RSP work is
not included in the named guest-thread totals.

Preparation's inclusive sampled user CPU was 68/190 ms: 4.36%/12.22% of
named guest user CPU, or 0.55%/1.08% of the whole process's sampled user CPU.
The walker, fog and HUD helpers are children of that measurement; their
inclusive percentages overlap. Its wall-time diagnostic includes scheduling
delays and samples only every sixtieth task after startup. Interior lists
contained 2,854–4,540 commands in 1P and 14,686–16,400 in 4P. The four-player
measurements do **not** satisfy the issue's sub-500 µs/task shortcut.
The no-LOD draw-distance rewrite, PVS, HUD pinning and interpolation hooks
had only a few attributed samples, or none. In particular, draw-distance had
two inclusive samples in 1P and none in 4P. An absent symbol at this resolution
is not evidence of zero cost or permission to cache writes across restoration.

The Gfx thread (`Thread-3`, confirmed by its `gfx_thread_func` stack) used
5.010/7.760 s of sampled user CPU, and RT64 Workload used 2.234/5.334 s.
`send_dl` accounted for 4.348/7.138 s inclusive; `GameFrame::matchScene`
accounted for 0.728/3.626 s inclusive on the workload thread. These are
separate from producer preparation on the guest thread.

One conservative completed renderer window inside each profile gives:

| Android workload | Game / presented FPS | Frame / GPU mean (ms) | Workload / matching mean (ms) |
| --- | ---: | ---: | ---: |
| 1P time trial | 29.5 / 40.9 | 17.1 / 7.7 | 26.9 / 1.9 |
| 4P split screen | 17.4 / 19.0 | 23.7 / 12.8 | 43.0 / 15.2 |

Native stdout and timestamped diagnostics bracket each capture. To exclude
five-second windows that might cross counter collection or post-processing,
the selection discards the first two newly completed renderer reports and
the last report. Each retained report is a 5.0–5.1-second window, not the
entire profile or a replay-wide FPS average. Renderer frame/workload times
include waits; GPU time is separate. Neither is exclusive guest CPU time.

The guest threads show CPU headroom, while four-player gameplay misses
30 Hz amid substantially larger renderer costs. This does not prove which
pipeline dependency limits every frame. There is no measured basis for a
guest-source replacement or draw-distance cache. Four-player preparation
does exceed 500 µs in this bounded sample; further pass-removal work belongs
with [issue 267](https://github.com/alondero/automobililamborghini-recomp/issues/267),
whose original renderer-side description predates the combined producer pass.
Any change must use the A/B gates below. Remaining four-player matching cost
is tracked separately by
[issue 429](https://github.com/alondero/automobililamborghini-recomp/issues/429).
No production optimization was attempted in this experiment.

### Reproduce the Android capture

Use a Windows host with the Android build prerequisites, MinGW/Ninja on PATH,
and `JAVA_HOME` set to the Android Studio JBR. Build and prepare the isolated
shell from the repository root:

~~~powershell
$env:ANDROID_HOME = "$env:LOCALAPPDATA/Android/Sdk"
python scripts/build_android.py --sdk $env:ANDROID_HOME --cmake "$env:ANDROID_HOME/cmake/3.22.1/bin/cmake.exe" --jobs 12
python tools/prepare_game_thread_profile_android.py --sdk $env:ANDROID_HOME
Push-Location scratch/gh426/shell
.\gradlew.bat --no-daemon assembleDebug
Pop-Location
adb install -r scratch/gh426/shell/app/build/outputs/apk/debug/app-debug.apk
~~~

Write the evidence's `platforms.android.configuration` object as UTF-8 JSON
to `scratch/gh426/graphics.json`. With the profiling app stopped, stage its
ROM, packaged assets, replay, settings, simpleperf and unstripped symbols:

~~~powershell
python tools/prepare_game_thread_profile_android.py --sdk $env:ANDROID_HOME --stage --graphics scratch/gh426/graphics.json
python tools/profile_game_threads_android.py both
~~~

Configure the compatible GPU driver in this isolated app before capturing;
these runs reused its previously staged Turnip installation. Do not overwrite
or clear the player's app to obtain it. Check for other device tests and any
required human unlock first. The runner rejects another running game package,
checks foreground focus, rejects sample loss and verifies the requested warp
and complete replay. Reports include self, inclusive and per-thread tables.
Manual review must still confirm symbol identity, stack coverage and comparable
interior diagnostic/renderer windows. Raw profiles/logs remain under
`artifacts/gh426/`; the evidence retains their hashes and aggregate attribution.
The preparation tool is developer staging, not validation of the launcher.

Prior interrupted captures from the handoff are excluded. One new attempt
failed before recording because it lacked simpleperf's `--in-app` flag. A
complete preliminary pair was superseded to add native stdout brackets;
the final pair above is the only Android pair incorporated in the evidence.

For other profiling tools, enable `RT64_RENDER_COST_REPORT=1`, run the executable with
`--verbose` or `--log-level=debug`, and set `LAMBO_WARP`, `LAMBO_WARP_MODE`,
`LAMBO_INPUT_REPLAY`, `LAMBO_INPUT_START_STATE=8`, `LAMBO_INPUT_START_DELAY=0`
and `LAMBO_INPUT_EXIT_ON_END=1`. Isolate graphics, controller Pak and user
configuration as the scenario runner does. Use a window: the checked-in
time-trial scenario is headless and therefore skips RT64. This checkout does
not read `LAMBO_LOG_LEVEL` or `LAMBO_LOG_CATEGORIES`; the CLI flag activates
the existing `gfx-policy` probe. Keep raw logs and profiles local; only
non-ROM aggregate evidence belongs in the repository.

Any proposed optimization must first identify a limiting hook or guest
function. Freeze the same replay and settings, exclude warmup, and use at
least five interleaved A/B runs with separate CPU, GPU and presentation
timings. Precommit acceptance of at least 80% lower targeted hook cost and
at least 0.5 ms/frame saved in the limiting stage. Preserve guest timing,
HUD/fog results, interpolation tags and configuration/save-state restoration.
No optimization has been implemented or tested against those thresholds.

### Rejected Android frame-matching sort experiment (2026-11-30)

An ARM64 comparison on the attached SM-T720 rejected a radix replacement for
the pair normalization in `GameFrame::matchScene`. Both arms were built from
the same `81b7a33` checkout with NDK 28.2.13676358 and the same private
`profile426` fixture: Android 11, Snapdragon 670/Adreno 615, Turnip
v25.3.0-R11 (`0x6402063`), Vulkan, 2560x1600 Display-rate output and 768x480
internal resolution. Fixed 4P replay input ran in mode 2. One warmup per arm
was excluded, then five interleaved pairs in AB, BA, AB, BA, AB order scored
updates 300--1350. The baseline used `std::sort` plus `unique`; the candidate
used the proposed stable radix sort, with the same instrumentation in both
arms. Each scored run completed and verified all 1,526 updates.

| Median of the five run medians | Baseline | Radix candidate |
| --- | ---: | ---: |
| Pair-normalization CPU | 9.485 ms | 8.050 ms |
| `GameFrame::matchScene` CPU | 14.493 ms | 12.925 ms |
| Workload wall time | 40.423 ms | 39.908 ms |
| Workload p95 | 76.829 ms | 75.510 ms |
| GPU p95 | 17.935 ms | 17.795 ms |
| Dispatcher updates/s | 17.071 | 17.057 |
| Successful presentations/s | 18.825 | 19.535 |

Normalization improved 15.1% and matching CPU 10.8%, below the predeclared
80% and 20% gates. Although each pair improved matching CPU and workload
median, the candidate update-rate median was marginally below baseline. The
candidate was therefore reverted rather than shipped. The full-output oracle
and a separate stack capture were not completed: repeated Android package
replacement operations force-stopped the profiling activity between oracle
arms. This failed experiment is not behavior or performance acceptance, and
the local raw timing logs remain ignored under
`artifacts/performance-audit-81b7a33/android-acceptance/`.

## CPU hot-path pass (2026-12-24)

The question was how much room is left for more ambitious features, and
whether a 100x speedup is possible. It is not possible for the whole game. The
game runs 30 updates per second by design, so each has 33 ms. On the desktop
test machine the game's own thread used 1.4 ms of that in 1P and 1.9 ms in
4P. Even a free simulation would save about 6% of the update time.

This pass removed waste from the busiest CPU functions instead:

- Patch 0080 reduces RT64's vertex loading, tile conversion, texture hashing
  and raster-scene allocation.
- RT64, the runtime and the recompiled game code are now built for the same
  x86-64 baseline (Nehalem, SSE4.2) that the main program already required.
- The panorama sky projects each slice edge once instead of up to four times
  per quad.
- The engine synth uses a rational approximation instead of `std::tanh`.
- The renderer reads `LAMBO_HEADLESS` once instead of on every pump.

### Measurements

Linux x64 virtual machine with 4 cores, software Vulkan (lavapipe), Xvfb,
640x480, no MSAA, original frame rate, circuit 1, 4P. `perf` sampled the CPU
clock. The builds ran in turn, twice each. Values are CPU milliseconds per
game update, one per run:

| Work | Before | After |
| --- | ---: | ---: |
| RT64 display lists, driver excluded | 3.65, 3.54 | 3.11, 3.11 |
| Workload thread, driver excluded | 0.37, 0.42 | 0.26, 0.23 |
| Game thread | 1.97, 1.93 | 1.85, 1.88 |
| `setVertexCommon` | 0.64, 0.64 | 0.43, 0.43 |
| Texture hashing | 0.53, 0.57 | 0.47, 0.39 |
| `addFramebuffer` | 0.22, 0.23 | 0.10, 0.08 |
| Engine synth | 0.51, 0.48 | 0.43, 0.39 |
| Panorama sky | 0.11, 0.09 | 0.07, 0.05 |

These are CPU savings, not a frame-rate result. Two runs show the direction
but are too few for a precise figure. Software Vulkan hides any effect on GPU
time. Windows, Android, a real GPU, weather, texture packs and high refresh
rates were not measured.

### Equivalence checks

- 900,000 texture hashes matched the pinned hasher.
- A headless 1,526-update time trial gave six byte-identical captures, the
  same VI count and the same final speed.
- Two runs of each build were recorded losslessly for 300 updates, then their
  distinct frames were compared. In 4P (recorded at 30 fps) all 296 frames of
  the old build also appeared in the new one. In 1P (recorded at 90 fps) 295
  of 296 did. Repeat runs of one build differ more than this, because the
  recorder misses some frames.
- The engine synth is not bit-exact. About 1 sample in 10,000 differs, by one
  step of the 16-bit output.

### Where the remaining time is

`drawIndexedTri` (about 0.7 ms) is now the largest RT64 function and did not
change.

## Link-time and profile-guided optimization (2026-12-24)

[Issue 270](https://github.com/alondero/automobililamborghini-recomp/issues/270)
asked whether these compiler options are worth using. Together they cut the CPU
time of the port's own code by 13-15%. Both are available as opt-in CMake
settings, off by default. The release builds do not use them.

`LAMBO_LTO` and `LAMBO_PGO` apply to the port, the runtime, RT64 and Plume. The
generated game code is left out, because mods replace its functions at run time.

### How to build

`LAMBO_PGO` needs GCC 12 or newer. Run `build.sh` first, which generates the
game code. Train on an ordinary display, or put `xvfb-run -a` before the
training command:

~~~sh
cmake -S . -B build/train -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DLAMBO_PGO=generate -DLAMBO_PGO_DIR="$PWD/build/pgo"
cmake --build build/train --target lamborghini_modern --parallel
python tools/train_pgo.py --exe build/train/lamborghini_modern
cmake -S . -B build/optimized -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DLAMBO_LTO=ON -DLAMBO_PGO=use -DLAMBO_PGO_DIR="$PWD/build/pgo"
cmake --build build/optimized --target lamborghini_modern --parallel
~~~

Training runs six short races: every circuit, in 1P, 2P and 4P. The profile
holds counters, not ROM data, but it only fits the exact source it was recorded
from. After a source change the compiler rejects the old profile, so train
again with an empty profile directory. A training build is slow and is not for
playing.

### Measurements

Linux x64 virtual machine with 4 cores, GCC 13.3, software Vulkan (lavapipe),
640x480, no MSAA. Values are mean CPU milliseconds per game update spent in the
game's executable, on all threads. Libraries and the graphics driver are not
included. Runs were paired, two at a time.

| Build | 4P circuit 3 | 1P circuit 5 |
| --- | ---: | ---: |
| Ordinary, first set | 4.58 (7 runs) | 2.94 (4 runs) |
| LTO only | 4.38 (7 runs) | 2.79 (4 runs) |
| PGO only, first profile | 4.50 (3 runs) | not run |
| LTO and PGO, first profile | 4.20 (7 runs) | 2.64 (4 runs) |
| Ordinary, second set | 4.68 (3 runs) | 3.10 (3 runs) |
| LTO and PGO, `train_pgo.py` profile | 4.00 (3 runs) | 2.70 (3 runs) |

The standard error of each mean is at most 0.05 ms. The first profile also held
menu and headless runs, and it gained less in 4P. Why was not investigated. The
measured races use a car or player count that the training did not use, but
both circuits were in the training.

The saving is about 0.7 ms of a 33 ms update in 4P and 0.4 ms in 1P. Including
the software graphics driver, total CPU fell by 1-2%. Machine code shrank from
20.5 MB to 13.8 MB, mostly because LTO drops unused debug plotting code. A
clean build took about 7 minutes, and the full sequence above needs two of them.

### Checks

These ran on the build with LTO and the `train_pgo.py` profile:

- All 704 generated and guest functions kept their own address, alignment and
  patch space.
- `tools/check_mod_support.py` passed, including the API, lifecycle, protected
  and native-library cases.
- `tools/run_runtime_acceptance.py --headless` passed.
- A 1,526-update headless time trial gave six captures identical to the
  ordinary build.
- Recorded frames of two runs per build were compared as in the previous
  section: 293 of 294 distinct 1P frames and 270 of 282 4P frames also appeared
  in the ordinary build. The ordinary build's own runs differ by a similar
  amount, because the recorder misses frames.

Not measured: frame-time percentiles, cold start, a real GPU, Windows, Android,
ARM64, and either option on the generated game code. Clang is not supported by
`LAMBO_PGO`.
