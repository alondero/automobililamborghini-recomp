# no_lod audit: LOD mechanisms in race scenes

Status: historical investigation with later addenda; current behavior is
controlled by graphics.json and the source policy files.

Historical labels in this page refer to local investigation themes: HUD
alignment, lens flare, split-screen HUD, sky matching, fog matching, scene
visibility, and per-car model detail. They are retained to preserve the
research trail, not as current issue requirements.

The scene builder `func_8000A6C0` is now
[guest source](scene-builder-source.md). Hook addresses inside it that this
page names are the original instruction positions; the same natives are
reached through named guest calls listed on that page.

Audit of every level-of-detail (LOD) reducing mechanism in race scenes (state
6/7/8) across one to four players, to scope the graphics.json no_lod policy.
Evidence is cited inline; anything not empirically verified is marked as a
probe or hypothesis.

The early headline in this document is historical. Later addenda found
additional scenery, radius, visibility-list, FOV-cone, car-distance, and
occlusion cases. Read the latest addendum and the current source policy before
describing no_lod as a single switch with one effect.

## 1. Inventory

### Axis A — MIPS distance-test geometry LOD (game code)

`tools/scan_lod_patterns.py` (re-run 2026-07-10) reports 34 distinct functions with an
FP-compare→bc1 fingerprint. Each candidate's compare was located in the recompiled C
(`RecompiledFuncs/funcs_*.c` carries per-instruction VRAM comments) and classified by
what the branch actually gates:

| Candidate (syms.toml name) | Compare VRAM | What the branch gates | LOD? |
|---|---|---|---|
| func_80060464 | 0x8005FA34 | per-car geometry detail vs 100.0u — **the A4 patch**; misread, see §12; the patch was removed | no — car contact height check |
| func_80056318 | 0x8005659C | texrect overlay sprite draw: `(f − 100.0) ≤ g` else per-object flag at 0x800A85F8+2i → skip. Emits G_RDPHALF_1/2 (0xB4/0xB3) + packed 12-bit rect coords via DL cursor 0x800A39CC. Called 3× from func_80050860 (2D overlay dispatcher) | **probe needed** — only surviving pop-up candidate |
| func_80032450 (now `guest/race_camera.c`) | 0x80031A04 | dist ≤ 100.0 → per-player camera-follow targets (0x800Bxxxx +0x69BC/0x69C0 copied to 0x800A2E48[i] with ±100 offsets) | no — camera math |
| func_800030F8 | 0x80002728 | attract/state timing after a `players < 2` check (players halfword = 0x800CE6A4) | no |
| func_80009158 (now `guest/pace_control.c`) | 0x8000874C | position-delta > 35.0 sets a flag | no |
| func_8000A6C0, func_8000F068, func_800152BC, func_800165FC | various | ratio/range/normalisation math on shared globals (0x800CE7C8 cluster) | no |
| func_800102D8 (sky emitter) | 0x8000F730 | angle wraparound at 360.0 | no |
| func_800170C4 (now `guest/vehicle_motion.c`), func_8001EC1C (now `guest/vehicle_physics.c`), func_8005AC84 (now `guest/wall_collision.c`) | various | clamps (±151, 6144, 135-fold) | no |
| func_80019D20, func_80028250 (now `guest/route_progress.c`), func_80037F5C | various | dot-product sign / atan2 quadrant handling | no |
| func_8002622C (now `guest/engine_update.c`), func_8002D37C | various | progress/AI table comparisons | no |
| func_8002AE94 (now `guest/track_triggers.c`) | 0x8002BEC8 | lap/position race logic (12.0 threshold on struct+0x58) | no |
| func_80036854 (lens flare, #40) | 0x80035CCC | flare angle bounds ±155 | no |
| func_80038D6C (now `guest/menu_screens.c`) | 0x80039364 | `200 − counter` timer clamp | no |
| func_8004384C (3D viewport builder) | 0x80043264 | angle wraparound at 256.0 | no |
| func_80045BDC | 0x800450D4 | timer thresholds 20.0/12.0 | no |
| func_8005E86C | 0x8005DE08 | stack-local bounds/extent comparison (collision-shaped) | no |
| func_80060DE4, func_80063AE8, func_80064DE0 | various | min/max select over distances returned by func_8006424C (closest-point / closest-opponent search) | no |
| func_800657CC | 0x800654D8 | sqrt == 0 guard | no |
| func_80067770 | 0x80066C58 | RNG threshold → counter increment | no |
| func_8006AE7C | 0x8006A558 | audio ramp on 0x8023xxxx globals | no |
| func_800757B0, func_800758F0 | 0x80074CC8/0x80074E30 | `c.eq.s f,f` NaN guards in libm sin/cos tails | no |
| func_8005F12C (now emitted real), func_8005F42C (an absorbed split fragment) | 0x8005E6DC/0x8005E898 | raw MIPS shape matches the min-select closest-point helpers above | no |

**Conclusion:** the ROM has exactly **one** geometry-LOD distance test (A4, shipped
always-on) and **one** unresolved sprite-gate candidate (func_80056318).

### Axis B — per-mode (player-count) rendering reductions

The environment-variant mechanism found in #84: func_800030F8 selects **variant 2** for
`players >= 3` (halfword 0x800A2FA0: 0 = 1P/2P, 2 = 3P/4P; per-circuit table ptr at
0x80098238, 28-byte rows — runtime-initialised, not static ROM data). Variant 2 differs
from variant 0 in (measured/disassembled, 2026-07-09/10):

| Knob | 1P/2P (variant 0) | 3P/4P (variant 2) | Status |
|---|---|---|---|
| Fog fm/fo | 25600 / −25344 (fog-near ndc_z 0.990) | 6400 / −6144 (0.960) | **FIXED** #83, `widescreen_fog_match` — stays outside `no_lod` per scope |
| Fog colour | (57,48,55) dusk grey | (4,4,16) near-black | FIXED #83 (same gate) |
| Sky panorama | emitter func_800102D8 called per viewport | call skipped (`slti $at,players,3` @0x80004E90); frame-clear fill colour (4,4,16) doubles as "sky" | **FIXED** #84 / PR #89, `widescreen_sky_match` |
| Scene lights | 3 lights | 2 lights | **REMAINING** — the only confirmed unaddressed per-mode reduction (suggested ticket 1) |
| Segment-2 base | 0x80000060 | 0x80000040 | asset-variant plumbing, not a knob by itself |
| Far clip / draw distance | — | — | **measured INTACT**: with fog widened (#83), distant terrain was already drawn in 3P/4P; smooth fog fade, no clip edge, in both RT64 and swrender |

### Axis C — RT64 knobs

`lib/rt64/src/common/rt64_enhancement_configuration.h` is the complete surface — six
fields total: `framebuffer.reinterpretFixULS`, `presentation.{mode,removeBlackBorders}`,
`rect.fixRectLR`, `f3dex.forceBranch`, `s2dex.{fixBilerpMismatch,framebufferFastPath}`,
`textureLOD.scale`. **The mip-bias / anisotropy / max-LOD / draw-distance knobs the map
speculated about do not exist in this RT64 vintage.** The two LOD-relevant knobs:

- `f3dex.forceBranch` — set `true` at `src/rt64_renderer.cpp:232`. Consumed per-command
  in `rt64_rsp.cpp:838/851` (G_BRANCH_Z/W always taken). Tunable per-frame (RT64's dev
  UI flips it live), so option-gating *would* be technically possible — but it stays
  always-on per scope.
- `textureLOD.scale` — set `true` at `src/rt64_renderer.cpp:234`. Consumed per-workload
  in `rt64_state.cpp:917`. Also per-frame tunable. **Inert for this title** (see Axis D).

### Axis D — texture LOD / mipmapping

**The game never enables RDP texture LOD.** Two independent checks (2026-07-10):

1. Code-built othermode-H words in RecompiledFuncs: the game's `G_SETOTHERMODE_H` (0xBA)
   commands touch only TEXTPERSP (`0x1301`), CYCLETYPE (`0x1402`), TEXTFILT (`0xC02`),
   TEXTLUT (`0xE02`) — zero TEXTLOD (`0x1002`) or TEXTDETAIL (`0x1101`) writes.
2. Whole-ROM scan for embedded DL words `BA001002` / `BA001101`: **0 hits**.

No mipmaps → no mip-pop exists, no per-texture bias to audit, and `textureLOD.scale`
has nothing to scale. This axis is empty.

### Axis E — fog / prim-depth / shading / particles / shadows / reflections

- **Fog** is F3DEX vertex fog, fully ROM-driven (3 code-built `G_SETFOGCOLOR` 0xF8
  emitters); per-mode difference fixed by #83's DL-rewrite. No other fog mechanism found.
- **Prim depth (`G_SETPRIMDEPTH` 0xEE):** zero code-built commands. (64 raw `EE000000`
  words in ROM are unattributed data with no DL context — no evidence of use.)
- **Geometry-mode toggles** (0xB6/0xB7, 18 code-built): shading-style state, not LOD.
- **Particles / shadows / reflections:** no per-mode or distance-gated mechanism
  surfaced in any measurement to date (#79/#83/#84 DL walks, swrender walker, RT64
  captures). No dedicated LOD system found in the scan either. Considered empty unless
  the Axis-B execution ticket's DL diff (below) surfaces something.

## 2. Impact ranking

1. **MEDIUM — 3P/4P scene lights (2 vs 3).** Constant shading difference vs 1P, visible
   in side-by-side comparison (noted "intact, deliberate" in PR #89); not pop-up, but
   per the map's goal ("3P/4P looks identical to 1P in LOD terms") it is the largest
   remaining per-mode reduction.
2. **LOW–MEDIUM (pending probe) — func_80056318 overlay-sprite gate.** A real
   draw/skip threshold on texrect sprites; unknown whether the gated class is ever
   visible as pop in normal race play. One breakpoint or DL-dump diff settles it.
3. **LOW (completeness probe) — per-mode car-mesh identity.** No evidence cars use
   simpler meshes in 3P/4P, but it has never been explicitly checked; a
   `LAMBO_RACE_DL_DUMP` vertex-count diff per mode closes it.
4. **NONE — everything else.** Geometry LOD (A4), G_BRANCH_Z/W (forceBranch), texture
   LOD (doesn't exist), draw distance (measured intact), fog/sky (shipped gates).

## 3. Patch surface (how to gate under `no_lod`)

**Config key** (all tickets share this): follow the `widescreen_fog_match` template —
`bool` global default `true` in `src/lambo_config.cpp`, JSON `no_lod` in
`to_json()`/`from_json()`, accessor `lambo::config::no_lod()` in `lambo_config.h` with
`LAMBO_NO_LOD=1/0` env override. No recompile needed for the key itself.

- **Lights match (ticket 1):** two implementation shapes, decide by measurement first —
  (a) DL-rewrite in the existing `lambo_fog_widescreen.cpp` walker pass (rewrite the
  `G_MW_NUMLIGHT` moveword / light movemem to variant-0 values when
  `no_lod() && players >= 3`), or (b) a query at the variant-2 light-count selection in
  `emit_environment` of `guest/game_flow.c` (same mechanism as #84's sky decision).
- **Sprite gate (ticket 2, if probe confirms visible pop):** smallest fix is a
  `[[patches.hook]]` at the 0x8005659C compare routing the condition through a native
  helper that returns "always draw" when `no_lod()` (pattern: #84's
  `lambo_sky_match_1p_guard`). Recompile needed.
- **Car-mesh identity (ticket 3):** measurement only; patch surface defined by findings
  (if meshes do differ per mode, it becomes a segment-base / model-pointer hook ticket).

## 4. Per-mode cross-check

| Mechanism | 1P | 2P | 3P | 4P | Evidence |
|---|---|---|---|---|---|
| Env variant | 0 | 0 | 2 | 2 | #84 disassembly: 0x800A2FA0 mapping in func_800030F8 (code read; 2P not separately captured live) |
| Fog fm/fo/colour | 25600/−25344/(57,48,55) | = 1P (variant 0) | 6400/−6144/(4,4,16) | = 3P | #83 measured 1P vs 3P live (headless fog prints); 2P/4P by variant mapping |
| Sky emitter | called | called per viewport (verified) | skipped → fixed PR #89 | skipped → fixed, verified live | #84 session: 1P/2P DL dumps unchanged; 3P+4P RT64 captures before/after |
| Scene lights | 3 | 3 (variant 0) | 2 | 2 | #84 disassembly of variant rows; **live verify in ticket 1** |
| Draw distance | full | full | full (fog was hiding it) | full | #83 measurement 2: RT64 + swrender, no clip edge, no geometry pop when fog widened |
| Geometry LOD (A4) | none | none | none | none | misread: a height check for car contacts, see §12. The patch is gone. |

Explicit-live-capture gaps (2P fog values, 4P fog values, per-mode light count) are
cheap to close with `LAMBO_WARP=1:3:0:<players>` + `LAMBO_RACE_DL_DUMP` — folded into
ticket 1's verification step rather than blocking this audit.

## 5. Suggested tickets (execution order)

1. **`no_lod`: config key + 3P/4P scene-light match** — introduce the `no_lod`
   graphics.json key (template above) and gate a lights-match mechanism on
   `no_lod() && players >= 3`. First step: capture variant-row diff live (read the
   per-circuit table behind 0x80098238 at 1P vs 3P via `LAMBO_RACE_DL_DUMP` RDRAM dump
   or ares) to get the full list of variant-2 deltas — anything else in the 28-byte row
   beyond lights/fog/segment-base joins this ticket's scope. Verify: RT64 3P/4P capture
   shows 1P-equivalent shading; 1P/2P DL dumps byte-identical. (~1 session)
2. **Probe + (conditionally) gate the func_80056318 overlay-sprite threshold** — gdb
   breakpoint on the skip path (or DL-dump diff with the flag forced) during a race
   lap; if a visible sprite class pops, hook the compare under `no_lod()`; if it's
   HUD-internal/invisible, close as no-op with the evidence. (~0.5–1 session)
3. **Per-mode car-mesh identity check** — `LAMBO_RACE_DL_DUMP` at 1P/2P/3P/4P, same
   vantage (LAMBO_WARP + drive_input), diff car-model vertex/tri counts. Expected
   result: identical → close as verified-empty; otherwise file the hook ticket the
   findings define. (~0.5 session, pairs naturally with ticket 1's captures)

No further tickets: axes C/D are empty (nothing exists to gate), and axis A beyond the
above is fully classified as non-LOD.

## 6. #84 verdict

**#84 was a per-mode rendering reduction (LOD-family), and it is already resolved** —
closed via PR #89 (2026-07-10) with its own default-on gate `widescreen_sky_match`,
following the same pattern as #83's `widescreen_fog_match`. It does **not** move under
`no_lod`: re-gating shipped defaults is explicitly out of scope for the map (same
ruling as the fog fix). `no_lod` covers only the *remaining* reductions (tickets above).

---

## 7. Addendum (2026-07-11): the audit missed the per-segment scenery layer

A 3P save-state investigation (paused just before visible pop-in) falsified two of this
report's conclusions:

- **"Per-mode draw distance is measured intact" was wrong for scenery.** The scene DL
  builder `func_8000A6C0` draws each track segment as up to three sub-DLs from its
  64-byte segment record (+0x4 road, +0x8 walls, +0xC far scenery: distant canyon
  relief, trees, trackside structures) — and gates the scenery emit on
  `slti $at, players, 0x2` + `beq $at, $zero` (0x8000CFA0/0x8000CFA4 in the segment
  loop; 0x8000D834/0x8000D838 for the camera's own segment). **2P, 3P and 4P races
  never draw the scenery layer at all**, which reads as short draw distance and pop-in;
  #83's fog widening unmasked it (the near-black variant-2 fog used to hide the gap).
  Fixed by the `no_lod` graphics.json key (default true): `[[patches.hook]]`s route
  `$at` through `lambo_no_lod_scenery_guard` (src/lambo_no_lod.cpp), so every mode
  takes the branch the way 1P does. The emit still self-gates on record+0xC being
  non-null, and the scenery DLs are streamed in all modes (verified from a 3P save
  state), so nothing is synthesised. Verified: 3P/4P scenery present and stable,
  `LAMBO_NO_LOD=0` frame pixel-identical to the pre-patch binary, 1P unchanged.
- **Why the scan missed it:** `tools/scan_lod_patterns.py` fingerprints
  *single-precision FP compares* only. This gate is an integer `slti` on the player
  count — a whole class (integer/per-mode branch gates inside DL emitters) the scan
  cannot see. Double-precision compares (`c.lt.d`, ~200 sites) were also outside the
  scan; the one guarding func_80060464's pair loop is a 0.01 epsilon, not a cull.
- **Misleading role classifications:** `func_8000A6C0` ("ratio/range/normalisation
  math") is actually the per-frame scene DL builder, and `func_80032450` ("camera
  math") also maintains the per-viewport segment machinery. Their Axis-A FP-compare
  verdicts stand; the role labels shouldn't be reused for navigation.
- **Residual (unmeasured impact):** at the same track spot the 1P frame emits 5
  segment groups ahead vs 3–4 per 3P viewport. With the scenery layer restored the
  horizon is filled and no chunk pop was visible in the verification captures; if a
  residual far-road pop shows up in play, the next probe is the per-viewport segment
  list builder (func_80032450 / the list consumed at 0x8000CD5C via 0x800A2F28).
- New diagnostic: `LAMBO_RACE_DL_DUMP_AT="n1,n2,..."` (with `LAMBO_RACE_DL_DUMP=<base>`)
  dumps the walked frame DL + RDRAM at exact send_dl counts — pairs with
  `LAMBO_STATE_LOAD` to diff the frames around a pop deterministically.

---

## 8. Addendum (2026-07-18): per-circuit draw-distance radii (the within-mode pop-in)

A user report of residual distance pop-in — worst on the city track — led back into the
scene builder `func_8000A6C0` and falsified the last of this report's "no mechanism
remains" claims, this time *within* a mode rather than between modes:

- **The builder distance-culls every segment it could draw.** Each frame it walks the
  camera segment's precomputed visibility list (up to 10 entries, 20-byte rows, `-1`
  terminated; table pointer `0x800CE678`, loaded from the track asset header
  `*(0x800A2238)+0x4`) and per entry computes `dist = sqrt(dx²+dz²)` from the camera.
  The entry is drawn only if `dist <` a radius fetched from a **float[6][5] table at
  `0x80088FD0`, indexed `[circuit (0x800CE794)][player-count (0x800CE6A4)]`** — a coarse
  test at `0x8000D370` (AND-ed with a 0.886 forward-cone on the view direction, double at
  `0x8008D8C0`), falling back to a fine test (`0x8000D568`) of up to 16 sub-points of the
  segment against the same radius plus a front-half-plane check.
- **The radii are authored per circuit for N64 fill-rate**, 1P column: 55000 / 50000 /
  40000 / 45000 / 35000 / 35000 (multiplayer columns drop to 20000–27500). The city
  circuits sit at the bottom — exactly the track where whole building blocks visibly pop
  at the radius edge. This is why "draw distance measured intact" (§1 Axis B) held on the
  circuit measured in #83 yet pop-in persisted elsewhere: the cull is per-circuit *data*,
  not per-mode code.
- **Why every scan missed it:** the compare is an FP `c.lt.s`, but against a *table load*,
  not an immediate — `scan_lod_patterns.py` classified func_8000A6C0's compares as
  "normalisation math" (§1) because the threshold never appears as a constant in code.
  The table has exactly two readers, both in this cull (whole-RecompiledFuncs scan for
  the `-0x7030(0x8009)` address pattern; the third hit is a `G_DL` word at `0x801F8FD0`,
  a false positive).
- **Fix (shipped under the existing `no_lod` key):** a `[[patches.hook]]` at
  `0x8000CD3C` (world-draw path, before the first table read) rewrites the 30 radii to
  1e9 each frame via `lambo_no_lod_draw_distance` (src/lambo_no_lod.cpp). Per frame, not
  once at load, because a savestate restore (#22) brings the ROM values back. The
  forward-cone and half-plane tests are untouched and the authored 10-entry visibility
  lists still bound what exists to draw, so no geometry is synthesised — segments the
  game already streamed simply stop being hidden. Residual pop beyond this is
  visibility-list-bound (an entry missing from the row entirely), a separate, larger
  change if it ever proves visible.

## 9. Addendum (2026-07-18): the visibility lists themselves (full-track walk)

The §8 residual proved visible the same day: a city-track savestate showed the camera
in segment 21 with **segment 54 only 1,027 units away and absent from the authored
row** — a parallel street (chimney and all) that block-pops the moment the camera's
row changes. Corrections to §8's data model, from re-reading the loop and the track
header rather than the row scan:

- **PVS rows are 10 fixed slots with `-1` holes, NOT `-1`-terminated.** The loop at
  `L_8000D028` always runs to its `slti 0xA` cap and `bltz`-skips negative slots
  (the skip branches to the increment, not out). `tools/pvs_distance_audit.py`'s
  original terminator-based parse silently dropped every entry after the first hole.
- **The segment count is not stored anywhere** — it is the PVS block size:
  `(header+0x8 − header+0x4) / 20` with the header pointer at `0x80098238`
  (`*(header)+0x0` is the 64-byte record list, `+0x10` the 16-byte test points).
  Circuit 5 has **55 segments** (1100/20), not the 42 a terminator-parse suggests;
  record 55 is all-null (a natural sentinel).
- **Every segment's road/wall/scenery sub-DLs stay resident for the whole race**
  (verified: all 55 records' three pointers valid in a mid-race savestate), so the
  authored rows are the only thing bounding reach.

**Fix (shipped under `no_lod`):** three natives in src/lambo_no_lod.cpp bend the
existing walk — `lambo_no_lod_pvs_entry` (hook after the row fetch `lh` at
`0x8000D058`) replaces each fetched entry with one from a synthesized all-segments
row (authored entries first, camera segment excluded, null-record segments skipped);
`lambo_no_lod_pvs_more` (hook over the `slti` result at `0x8000D904`) widens the
10-iteration cap to the synthesized length; `lambo_no_lod_seg_list_clamp` (hooks at
`0x8000D8D0`/`0x8000D920`) clamps the per-frame drawn-segment-list index to slot 20 —
the list at `0x800B6758` has **21 slots** (`0x800B6782` is the next global) and
accumulates across viewports without reset, so the widened walk can exceed it in
split screen; excess appends collapse onto the last slot and the `-1` terminator
lands on top. The per-entry forward-cone tests are untouched: they are frame-coherent
view culling, so segments now emerge at the horizon/screen edge instead of popping on
row-membership changes. Verified on the reporting savestate: stock walk draws
`[21,22,23,24]`; widened walk draws `[21,22,23,24,25,48,49,50]` (+645 triangles into
the pipeline), `LAMBO_NO_LOD=0` restores the stock list bit-for-bit, and a 4P race
smokes clean with the list clamp holding.

## 10. Addendum (2026-07-18): configurable draw distance (`draw_distance`)

Unlimited reach (§8's 1e9 radii + §9's full-track walk) exposes geometry the track
authors relied on the radius cull to hide: segments across the map render with
nothing modelled in between (distant track pieces "float in the sky"), and scenery
sub-DLs appear from angles their PVS rows deliberately excluded. The forward-cone
tests can't help — they are view culling, not occlusion.

So the §8 radius rewrite is now a dial instead of a switch: `lambo_no_lod_draw_distance`
writes `authored_radius x draw_distance` per frame, where the authored `float[6][5]`
values are a compiled-in copy of the ROM table (extracted from the .z64 at `0x89BD0`
= vram `0x80088FD0` − `0x80000000` + `0xC00`; the live RDRAM copy is not a usable
baseline because the hook itself rewrites it every frame and a savestate captured
mid-race restores the rewritten values). graphics.json keys: `draw_distance` (global,
default **1.5**) and `draw_distance_circuit` (6 per-circuit multipliers, like
`fog_scale_circuit`); `0` = unlimited (the previous behaviour); `LAMBO_DRAW_DISTANCE`
env overrides both. The §9 full-track walk is unchanged — it supplies the candidates,
the scaled radius bounds reach, so the authored 10-slot rows still never limit what
is drawn within the radius.

Default rationale: the worst measured authored-radius pop (§8: circuit 5 segment 31
at ~51k units vs its 35000 radius) needs ≥1.46x, so 1.5 fixes every measured pop
while staying close to authored reach. With the multiplier the per-mode budget
*ratios* (multiplayer columns 20000–27500) are preserved rather than flattened.

## 11. Addendum (2026-08-24): the forward-cone cull is FOV-coupled (camera_fov_add pop-in)

A user report of peripheral pop-in with `camera_fov_add > 0` — persisting with
unlimited draw distance and the full-track walk on — surfaced the one cull gate this
audit had classified as "frame-coherent view culling, not pop-in" and left untouched:

- **Both §8/§9 cull paths are AND-ed with an authored forward-view cone**, stored as
  a double `0.886` (~27.6° half-angle) at `0x8008D8C0` (coarse entry-level test, read
  at `0x8000D38C`) and `0x8008D8C8` (per-sub-point fine test, read at `0x8000D588`).
  A whole-RecompiledFuncs scan confirms these loads are the constants' only readers.
  The width matches the authored N64 frustum (1P vFOV 40° → ~26° horizontal half-angle
  at 4:3), so it was invisible until the projection widened.
- **Why unlimited radii don't help:** with radius = 1e9 every distance test passes and
  the *cone* becomes the effective gate. Geometry outside ~27.6° off the view axis is
  culled while already rendered once `camera_fov_add` pushes the frustum past it, and
  pops in as it crosses the authored boundary — exactly "appears from nowhere at the
  periphery".
- **Fix (independent of `no_lod`, shipped with the camera knobs):** each guPerspective
  call's authored/adjusted FOV pair computes a widened cosine (`lambo_view_cone_cos`,
  src/lambo_camera_projection.h — tan-space scaling that keeps the cull boundary in
  lockstep with the screen edge) and the existing world-draw hook rewrites both doubles
  per frame (same savestate rationale as §8). At `camera_fov_add == 0` the stored bits
  are bit-identical to the ROM double (C literal `0.886` == ROM bytes,
  `0x3FEC5A1CAC083127`), pinned by test.

---
## 12. Addendum (2026-08-27): the car-distance halfword (and the `func_80060464` reclassification)

A user report that "car models still change with distance" after the scenery work
shipped sent the camera back into `func_8000A6C0`. The same builder that draws
the segments also draws the cars, and the chosen-car-model axis lived in a place
none of the previous work touched.

**The mechanism (issue #165).** Each frame the builder computes a per-car scaled
camera distance (sqrt of scaled dx²+dy²+dz² between the viewport position and
the per-car record at `0x800B69B0 + i*268`, indexed by the sp+0x1B2 car
counter), truncates it to a halfword at guest `0x80098720` (sqrt at vram
`0x8000C0A4`, store at `0x8000C0BC`, 3P/4P ×1.5 re-store at `0x8000C104`), and
an 8-entry threshold ladder over each car-type struct's halfwords picks which
model DL to emit from the struct's `models[8]` array (ladder at
`0x8000C17C-0x8000C1DC`, emit at `0x8000C218-0x8000C25C`). A second overlay
pass repeats the ladder at `0x8000E210-0x8000E2C4`. A `>=150` check at
`0x8000C2C4` gates the far path. The structs are runtime asset data (e.g.
`0x8018F0C0`: thresholds `[25,10,50,32,200,...]`, models
`[full, mid, mid, low×5]`). The low-tail entries are the simplified meshes
the user sees swap in with distance.

Verified empirically (2026-08-27): read-watchpoint on the struct threshold
table at `0x801AB3F0` (the function rom offset of the struct row for the
near-detail family) fired with consistent `0x8000C0AC` and `0x8000C1B4` return-
address candidates, both inside `func_8000A6C0` (the scene builder). DL-walk
diff (`LAMBO_RACE_DL_DUMP_AT`) of the same send_dl count with stock vs. patched
showed the level-varying model family (`0x801A9E68`) swapping to its
near-detail entry (`0x801A9998`) under the fix.

**The fix (issue #165, shipped in this branch).** Native
`lambo_no_lod_car_distance(distance)` in `src/lambo_no_lod.cpp` answers zero
for the halfword at `0x80098720`; the guest scene builder stores the answer
after the 3P/4P scaling and before all readers (the original `0x8000C108`
position). With `no_lod()` on, every consumer takes its closest/most-detailed
branch. With `no_lod()` off, the native returns the authored distance and ROM
behavior is bit-for-bit preserved. Native
is gated on the existing `no_lod()` graphics.json key — no new toggle. Hook
block lives in both `lamborghini.us.toml` and `scripts/gen_syms_toml.py`'s
`PATCH_BLOCKS` per the repo's documented gotcha (gen must carry live blocks
or a regen silently drops them).

**Reclassification of `func_80060464` (issue #4, the "A4" patch).** The
audit §1 Axis A classified `func_80060464` as "per-car geometry detail vs
100.0u — the A4 patch; branch already NOP'd at recompile". On re-reading the
disassembly this is wrong: the function is a nested pair loop over cars,
computing `dist - (radius_i + radius_j)` and a separate threshold at 100.0,
then dispatching to either a detailed OBB contact test (`func_80063D80`)
and an impact handler (`func_8005EC74`) or a simple far-path collision
update. It's car-*pair collision/proximity processing*, not render LOD. The
patch (bc1f at `0x8005FA3C` NOP'd to always fall through) was therefore
silently neutral — harmless, but it never addressed the user's visible
symptom. (**Correction, 2026-12-22:** it was not neutral. The pair distance is
measured on the flat, and the 100.0 test compares heights. Without it, cars on a
bridge touched the cars below. The patch was removed;
`tests/test_car_height_contact.cpp` checks it.) The audit table entry should be read as "neutralised car-pair
collision branch", not "geometry-LOD gate". Future readers: do not trust
the original classification without re-reading the disassembly. The
isometric pair-loop shape, the per-pair `-0x17D0` record-base computation
(`lui $t9, 0x800D; addiu $t9, -0x17D0` = `0x800CE830`), and the calls to
`func_800631F8`/`func_8006364C`/`func_80064364` are all characteristic of the
collision system, not the render system.

**Why `scan_lod_patterns.py` missed it.** The scan fingerprints
single-precision FP compares against immediates; this mechanism uses (a) a
truncated integer halfword (single-precision *output* of a sqrt, stored as
`signed short`), (b) threshold values loaded from runtime asset data via
`lhu $at, 0($t6)` (table load, no immediate), and (c) integer `slt`
comparisons in a ladder. Two of the three primary blind spots this report
already documents (§7: integer gates; §9: table-loaded thresholds), but the
scan was never re-run to catch this on the runtime data because it's
deployed during races from a non-ROM address. `tools/scan_lod_patterns.py`
should grow an integer-ladder fingerprint if it's to catch future cases.

**Makes #93 a partial no-op.** Issue #93 ("Per-mode car-mesh identity check")
predicted a per-mode car-mesh axis gated under `no_lod() && players >= 3`. That
prediction was wrong — the actual axis is per-frame and shared across player
counts, so `no_lod()` alone is sufficient. The per-mode identity check (do
3P/4P render simpler meshes?) is still worth running but no longer motivates
its own hook ticket.

---
*Method note: MIPS classification used `tools/scan_lod_patterns.py` output cross-read
against the recompiled C (per-instruction VRAM comments) rather than raw disassembly;
extraction script preserved in the session scratchpad. ROM scans were byte-pattern
searches over the .z64. Per-mode facts cite the #83/#84 measurement sessions
(2026-07-09/10); nothing in this report rests on unverified session notes except where
marked "probe needed".*

## 13. Addendum (2026-09-03): circuit 6 synthesized-wall occlusion

The full-track PVS synthesis on circuit 6 (index 5) exposed a canyon wall across
the upper road at camera segment 2. The authored row is
`[3,4,5,-1,1,0,-1,11,-1,-1]`; segment 55 is therefore not visible from that
camera in the ROM path, but the synthesized extras previously appended it.

A settled savestate frame-DL bisection first separated road (`record+0x4`), wall
(`+0x8`), and far-scenery (`+0xC`) targets, then identified one occluded segment:
circuit index 5, camera segment 2, segment 55. Replacing only that root `G_DL`
with `G_SPNOOP` removed the obstruction; the final row gate produces the
identical framebuffer hash while omitting segment 55 from synthesized extras.
The wall DL `0x802E7BE0` is diagnostic evidence from that bisection, not a
runtime identity check.

`src/lambo_no_lod_policy.cpp` keeps that segment out of camera segment 2's
synthesized extras only. Other camera rows are unchanged, and if an authored row
explicitly names segment 55, the stock-prefix pass still emits it normally. The
row builder checks only the existing road-pointer renderability field
(`record+0x4`); wall and far-scenery pointers are not read by this exception.

## 14. Addendum (2026-10-29): synthesized-row caching measured, not adopted

[Issue 266](https://github.com/alondero/automobililamborghini-recomp/issues/266)
asked whether the per-walk row synthesis (§9, §13) should keep a validated row
while a viewport's camera stays in one segment. It should not. Building a row
costs at most a few microseconds per frame, and in the game a safe cache check
costs as much as the rebuild.

**What a safe cache hit must still read.** The row depends on the circuit index
and its `no_lod_circuit` toggle, the header pointer and its `+0x4`/`+0x8` PVS
bounds, the live PVS pointer, the record-list pointer, the camera segment, the
camera row's 10 authored slots (Track Lab corrections and savestate restores
both rewrite these in guest RAM), and every record's road pointer
(`record+0x4`). A key without the record scan is unsafe, because guest buffers
are reused across track loads and a restore rewrites the records in place.
That scan is the same per-segment read loop the builder already runs. A cache
invalidated only by events (track load, restore, Track Lab, toggles) could skip
the scan, but it would have to trust that nothing else writes those records.
That is the general guest-memory revision tracking the issue ruled out. It
would also save no more than the whole build, measured below at 2.4
microseconds or less per walk.

**Method.** Measured at commit `51187bf` on Windows 11 with a Ryzen 9 3900X,
MinGW GCC 15.2.0 and the USA ROM (SHA-256
`CAB2467684A58BC19C787423D704A961AA497629763367D9FE691172DE58591C`). A
temporary probe in `lambo_no_lod_pvs_entry` (not committed) timed, with the
CPU timestamp counter, the existing row build and a full validation of the
inputs above on every viewport walk. It alternated which ran first so neither
always found warm caches. On every would-be hit it compared the rebuilt row
with that viewport's previous row. Global `no_lod` was on and
`no_lod_circuit` was forced on for all six circuits; the pro circuits ship with
it off. 1P runs replayed the checked-in
`recordings/circuit-N-time-trial-car-0.jsonl` laps. 2P runs (all six circuits)
and 4P runs (circuits 1-3) started from the warp with no input, so the cars
stayed put: the best case for a cache. The warp source notes that the ROM
offers only three tracks to three or four players; that was not checked in the
menus.

Headless runs, in microseconds per walk:

| Circuit | Segments | 1P would-hit | 1P rebuild mean / p95 | 1P validate mean / p95 | 2P rebuild / validate mean | 4P rebuild / validate mean |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | 25 | 1473 / 1500 | 0.85 / 1.51 | 1.10 / 1.72 | 0.41 / 0.62 | 0.28 / 0.35 |
| 2 | 29 | 1769 / 1800 | 0.95 / 1.71 | 1.27 / 1.95 | 0.44 / 0.67 | 0.29 / 0.40 |
| 3 | 30 | 1868 / 1900 | 0.93 / 1.58 | 1.09 / 1.76 | 0.48 / 0.81 | 0.30 / 0.40 |
| 4 | 75 | 2347 / 2400 | 1.33 / 2.41 | 1.31 / 2.31 | 0.63 / 0.98 | n/a |
| 5 | 55 | 2157 / 2200 | 1.16 / 1.98 | 1.21 / 2.01 | 0.56 / 0.93 | n/a |
| 6 | 67 | 2548 / 2600 | 1.18 / 2.04 | 1.16 / 1.90 | 0.62 / 0.85 | n/a |

The stationary runs would have hit on 2297-2298 of 2300 2P walks and 4493-4496
of 4500 4P walks. All 15 runs had zero mismatches: unchanged inputs always
rebuilt the identical row. The frame interval (time between successive walks
of the first viewport, including the wait for the retrace) was 31.0-31.2 ms at
p50 and 46.5-46.9 ms at p95 under the headless renderer. Two windowed D3D12
runs on an RTX 3080, in microseconds per walk and milliseconds per frame:

| Run | Rebuild mean / p95 | Validate mean / p95 | Frame p50 / p95 |
| --- | --- | --- | --- |
| Circuit 4, 1P replay | 0.97 / 1.83 | 0.91 / 1.81 | 33.4 / 35.7 |
| Circuit 1, 4P from warp | 0.28 / 0.71 | 0.33 / 1.15 | 49.9 / 67.1 |

The slowest p95 row build, 2.4 microseconds (headless, 75 segments), is under
0.01% of the windowed 35.7 ms p95 frame. Four 4P walks average about 1.2
microseconds per frame. A cache hit that cost nothing still could not move p95
frame time measurably. In the game, validation was 17-34% slower than
rebuilding on circuits 1-3 and within 5% on circuits 4-6. That is the issue's
own condition for keeping the simpler implementation, so the uncached builder
stays. It reads live guest memory on every walk, so by construction it needs no
invalidation for track loads, savestate restores, Track Lab corrections, toggle
changes or camera-segment changes.

Not performed: Track Lab and savestate-restore runs, a 2P or 4P run with moving
cars, and a measurement of game-thread CPU busy time (the frame interval above
includes waiting). Production code is unchanged, so these would have been
regression checks of existing behavior.

The opt-in `lambo_no_lod_row_benchmark` repeats the per-segment part of the
comparison without a ROM. It runs the production `build_synthesized_row`
against a validation that re-reads the authored row and every record's
renderability, one million rows per circuit size. Medians of three samples on
the same machine and compiler:

| Segments | Rebuild (ms per million rows) | Validate (ms per million rows) |
| --- | --- | --- |
| 25 | 61.5 | 40.8 |
| 29 | 68.8 | 43.4 |
| 30 | 67.0 | 43.3 |
| 55 | 119.2 | 56.2 |
| 67 | 140.5 | 63.5 |
| 75 | 159.8 | 71.0 |

Here validation is 1.5-2.25 times as fast as rebuilding, saving at most about
0.09 microseconds per row. In the game, rebuilding cost 8-14 times its
benchmark time and validation 18-29 times. A plausible but unmeasured cause is
that the game's reads arrive about 30 ms apart and miss the CPU caches, while
the benchmark loop keeps the whole track cached. Use the benchmark as an upper
bound on the possible saving, not as the in-game ratio. Measure again with the
probe method above if the row policy gains per-segment work beyond the record
check and the exclusion table.
