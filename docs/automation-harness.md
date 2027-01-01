# Automated game harness

Status: implemented developer harness; requires a built executable and matching
generated output. It is not a player feature.

The harness makes a real game run repeatable and bounded. It starts through the
normal race loader (or a local save-state), applies effective N64 input on game
updates, captures frames, and emits a JSON result that a script can assert on.
It does not replace physics, teleport the car along a route, or invent a second
simulation.

## Why input replay is the first driver

The repo already had four useful pieces: `LAMBO_WARP`, RDRAM save/load, the
headless software renderer, and fixed held/pulsed input. The alternatives were:

- Reuse the game's demo or opponent AI. This is the best prospective closed-loop
  driver, but the player/AI slot handoff and lap semantics have not yet been
  verified. Enabling it by guessed flags could test a different code path from a
  human-controlled race.
- Steer from screenshots or synthetic OS key events. That is wall-clock and
  focus dependent, Windows-specific in the existing helper, and too slow for a
  reliable 30 Hz feedback loop.
- Keep a save-state atlas. This is excellent for settled visual bug locations,
  but it neither drives through gameplay nor captures native thread state.
- Record the final guest-visible input. This exercises the normal controller,
  vehicle, physics, race, and rendering paths; works headlessly; and is small
  enough to ship and inspect. That is the implemented baseline.

Open-loop input can drift after intentional physics changes or collisions. Record
time-trial runs where possible. If that becomes limiting, the next step is to
measure the original AI/demo seam or add feedback against verified vehicle pose
and waypoint fields—not to hide divergence with teleports.

## Run a scenario

### Windows menu helper

`tools/drive_input.py` controls an **already running window**; it is not a
headless game runner. `press <key>[,key] <ms>` sends literal physical keys and
never reads or writes the player's Controls profile.

The seeded player-one keyboard profile is the `keys[]` table in
`src/ui/lambo_frontend.cpp`. The key column holds the names `press` takes:

| Input | Key |
| --- | --- |
| A | `x` |
| B | `c` |
| Z | `z` |
| START | `enter` |
| L | `q` |
| R | `e` |
| C_UP | `i` |
| C_DOWN | `k` |
| C_LEFT | `j` |
| C_RIGHT | `l` |
| STICK_LEFT | `left`, `a` |
| STICK_RIGHT | `right`, `d` |
| STICK_UP | `up`, `w` |
| STICK_DOWN | `down`, `s` |

`press --help` prints the same mapping, generated from it.
`tests/test_drive_input.py` parses the C++ table and this page's table, and
fails when either disagrees with the driver, so the documented mapping cannot
drift silently.

Space, Left Shift and F are sendable physical keys that this profile does not
bind. I/J/K/L are the C buttons here, not the D-pad, and the arrows steer.
A player who remapped their Controls is not covered by this table. Disconnect
controllers before a keyboard-only test and restart: startup assigns player one
to a connected controller when one is available, otherwise to the keyboard.
This helper posts keyboard messages, so it can only drive a keyboard-bound
player one at all.

For example, `python tools/drive_input.py press d 600` sends stick-right. In a
supervised v0.9.0 release check with a fresh configuration and no controller,
A/D at 600 ms moved left/right, W/S at 150 ms moved up/down, X and Enter
confirmed, and C went back. The helper reached the Championship screen using
those controls. Space did not confirm. Timings depend on the menu; successful
posting alone does not establish that SDL or a menu accepts a key.

The helper requests per-monitor-v2 DPI awareness before looking up a window,
so capture and click coordinates use physical client pixels. Initialization
accepts an already active per-monitor-v2 context, but fails if Windows refuses
the request and the current context differs, rather than silently using
virtualized coordinates. A failed `PostMessageW` is reported with a non-zero
exit instead of being ignored. A key or button that went down is released again
before that error propagates, and the same cleanup runs when the command is
interrupted with Ctrl+C, so a held key is released rather than left down. The
release is best-effort: if Windows keeps rejecting it, the command still exits
non-zero and names the input it could not release, but that input stays held in
the game until something else releases it. An error that caused the cleanup is
re-raised unchanged rather than replaced by the cleanup failure. This
Windows-only helper requires the per-monitor-v2 DPI APIs; older Windows
versions lacking those exports fail with an `AttributeError` before accessing
any window. `python tools/drive_input.py --help` needs no running game or window
lookup. Run `python tests/test_drive_input.py` for window-free message and DPI
tests; they are registered with CTest wherever python is available.

The same supervised check measured 144 DPI (150% scaling) and a 1600x900 client
area; helper captures were uncropped 1600x900 images. Left Shift and the C
buttons were not separately validated. The championship exit reported in #318
was not exercised and remains separate.

An earlier revision of the driver recorded a proven route to a 1P arcade race
from attract (`enter, enter, x, x, x, x, x, x`). It was not re-validated under
this profile, so it is not repeated here as fact. Use the scenario runner below
for a repeatable race, including `scenarios/menu-to-race-smoke.json`.

### Scenario runner

After building `lamborghini_modern`, run:

```sh
python tools/run_game_scenario.py scenarios/harness-smoke.json
```

Use `--exe PATH` for a non-default build and `--artifacts-dir DIR` to choose the
artifact parent. Each invocation gets a unique directory containing the original
scenario, a rerunnable `scenario-resolved.json`, copied replay/save fixtures with
a small size manifest, the managed environment, stdout/stderr, the native
`harness-result.json`, and the runner's final `runner-result.json`. A wall-clock
timeout is only a deadlock backstop; input timing never uses it.

The smoke trace holds A after the starting countdown and then releases it. It
proves warp, game-clock replay, vehicle motion, rendering, clean EOF, and result
assertions; it is deliberately not presented as a completed lap.
`scenarios/harness-one-frame-a.json` is a shorter timing regression proving that
even a one-frame A press reaches the guest pad and a full dispatcher update.

A scenario can select these fields:

```json
{
  "schema": 1,
  "name": "circuit-1-lap",
  "headless": true,
  "warp": "1:1:0:1",
  "warp_mode": 0,
  "max_vis": 7200,
  "input": {
    "replay": "../recordings/circuit-1-time-trial-car-0.jsonl",
    "start_state": 8,
    "start_delay": 0,
    "exit_on_end": true
  },
  "capture": {
    "path": "circuit-1-last.bmp",
    "state": 8,
    "every": 300
  },
  "expect": {
    "max_state_at_least": 8,
    "replay_complete": true,
    "min_swaps": 60,
    "min_abs_player_speed": 10,
    "capture": true
  }
}
```

`music_tone` puts a tone of 440 Hz in the run's own music folder under the name of a place,
for example `circuit-1`. `LAMBO_AUDIO_DUMP` in `developer_env` names a file in the folder of
the run.

`warp` uses the existing `circuit:laps:car:players` syntax. `warp_mode: 0` is
time trial; omit it for the normal single-race mode (`2`). Modes 1 and 3 are
the other player race modes; the menu's Arcade race measured as mode 1. Relative replay and
save-state paths resolve beside the scenario file. Capture paths are always
relative to that invocation's unique artifact directory, so concurrent runs
cannot consume or overwrite each other's evidence. The runner clears inherited
input/warp/state variables and redirects graphics config and Controller Pak
storage into the same isolated directory. It also runs from copied replay/save
fixtures, so changing the source file during a run cannot change its evidence.
The scenario wrapper accepts the native warp's supported car models `0` through
`23`. A valid selector is not evidence that every model has passed a renderer
or ray-tracing capture; feature coverage must still name the measured models.
The developer warp also accepts 1–2 laps for short tests even though the normal
single-race menu starts at 3; this is an explicit harness extension, not a claim
about menu options.

When Circuit 1 is warped to, `developer_env` may set `LAMBO_WDC_COURSE` to a
1-based imported World Driver Championship course number. This is a harness
selector for prepared course-cache testing; normal players still browse with
the circuit arrows.

`developer_env` may also set `LAMBO_CAMERA_ORBIT` and `LAMBO_CAMERA_VIEW`, which fix
the race camera for a capture, `LAMBO_PHYSICS_RATE` and `LAMBO_NATIVE_TICK_RATE`; see
[configuration](configuration.md). A recording only repeats its drive at the physics
rate it was made with, and at a game rate of 30.

Choose either `warp` or `state_load` as the bootstrap for a scenario. Combining
them is rejected because the save-state hook runs after the warp hook and would
restore the warp's guest configuration in the same update, making the requested
track assertion ambiguous.

## Record a drive or lap

Launch a windowed time trial and drive it normally. PowerShell example:

```powershell
$env:LAMBO_WARP = '1:3:0:1'
$env:LAMBO_WARP_MODE = '0'
$env:LAMBO_INPUT_RECORD = 'recordings/circuit-1-time-trial-car-0.jsonl'
$env:LAMBO_INPUT_START_STATE = '8'
./build/lamborghini_modern.exe --console --verbose
```

Recording begins on the first top-level game update in state 8, so it includes
the race countdown. Close the game after the desired finish; the trace is
atomically published only after clean finalization. Consecutive identical input
frames are run-length encoded. Record one trace for each initial
track/car/mode/state combination that needs coverage.
Keep a short neutral pre-roll (the checked-in smoke uses one) and replay from
the same warp or settled save-state so the first button-edge history matches.

To record from an exact local fixture, set `LAMBO_STATE_LOAD` instead of a warp.
The save-state rule still applies: park and let asset
streaming settle before saving. An `.lstate` contains only the low 8 MiB of guest
RAM, not native thread, renderer, or audio state. Loading another state after
playback or recording begins is therefore reported as an explicit failure rather
than silently rewinding only half of the system.

New debug saves retain authored fog words so density is applied once after a
restart. Legacy snapshots without that baseline marker are rejected when
non-default density would rescale an unknown value. For an old snapshot, use
default density to inspect the stored state, or make a new save from a fresh
race. The [HUD notes](HUD.md#idempotent-fog-correction) describe the file marker
and the restart regression.

## Direct record/replay controls

| Environment variable | Meaning |
|---|---|
| `LAMBO_INPUT_RECORD=path` | Record one effective-input trace; mutually exclusive with replay. |
| `LAMBO_INPUT_REPLAY=path` | Replay a validated trace exclusively on controller port 0. |
| `LAMBO_INPUT_START_STATE=n` | Arm until this top-level game state; default `8` (race). |
| `LAMBO_INPUT_START_DELAY=n` | Wait this many game-dispatch updates after reaching the state. |
| `LAMBO_INPUT_EXIT_ON_END=0/1` | Exit after replay EOF; default `1`. Input stays neutral at EOF. |
| `LAMBO_HARNESS_RESULT=path` | Atomically write the machine-readable final outcome. |

Scenario replay defaults to requiring EOF even when `exit_on_end` is false. Set
`expect.replay_complete` to false explicitly for a deliberately partial run; the
runner still requires that at least one trace frame reached a game update.

## Changing settings during a run

`championship` starts a season in place of a `warp`, in the form of the player's
`championship.json` ([race modes](race-modes.md)). `garage` is the paint of the cars, in the
form of `garage.json` ([paint shop](paint-shop.md)). `ghosts` lists `.ghost` files for the
run's own folder ([ghosts and replay](ghosts-and-replay.md)). With
`"developer_env": {"LAMBO_AUTOPILOT": "1"}` the port drives player one's car.

`settings_steps` changes player settings at fixed updates of the race, pause included.
A step with `"state"` counts the updates of that game state instead of the race, such as 6
for the menus. Settings that are left out keep their value. Nothing is saved. An optional `"orbit"`,
such as `"35:8"`, also turns the camera like `LAMBO_CAMERA_ORBIT`.

`"hold_ms"` stops the race before that update for up to 10,000 milliseconds, so that a
short event can be photographed. Leave at least 2,000. When any step has it,
show_feature.py captures only the held pictures.

~~~json
"settings_steps": [
  {"frame": 460, "set": {"post_bloom": "Off"}},
  {"frame": 510, "set": {"post_bloom": "High"}}
],
"compare_frames": [
  {"steps": [1, 2], "box": [0.38, 0.62, 0.62, 0.72], "changed_at_least": 0.2}
]
~~~

[show_feature.py](../tools/show_feature.py) captures one picture for each step. On Windows,
`--renderer rt64` opens the game on your desktop and takes pictures of the window of its
own run, so several runs can be open at once.
`compare_frames` measures two of them inside a box of left, top, right and bottom, as
parts of the picture. The checks are `identical`, `changed_at_least` and
`changed_at_most` (share of pixels), `detail_at_least` and `detail_at_most` (steepness of
edges, as a ratio), `brighter_at_least` (levels), `redder_at_least` (red divided by blue, as
a ratio) and `warmer_at_least` (share of bright orange and yellow pixels, more than in the
first picture). `second_box` measures the second picture in another place; with the same
step twice it compares two places of one picture. A recording that pauses the race
holds the scene still, so every difference comes from the settings. The headless runner
applies the steps but captures no pictures for them.

## Limits on logged numbers

`expect.log_values` reads numbers from the log. Each entry has a `pattern`, a regular
expression with one group around the number, and one or more limits:

~~~json
{"pattern": "fov_add=([-\\d.]+)", "max_at_least": 11.75, "min_at_least": 0}
~~~

The limits are `max_at_least`, `max_at_most`, `min_at_least`, `min_at_most`,
`last_at_least` and `last_at_most`. No match, or a value that is not a number, fails.

`graphics` can set the player settings listed in `GRAPHICS_VALUES` in
[run_game_scenario.py](../tools/run_game_scenario.py).

The windowed `scenarios/rt-sun-provenance.json` enables
`diagnostics.rt_sun_probe: true` and requires `expect.sun_probe: true`. This is
an explicit managed diagnostic: inherited LAMBO variables are still cleared.
The runner verifies a provenance log was emitted; it does not infer a physical
sun or validate hardware shadow pixels. See [sunlight findings](rt-shadows.md).

`scenarios/rt-presented-materials.json` and `rt-overlay-differential.json` add
`diagnostics.rt_task_capture` and `rt_render_capture`, requiring both native
`expect.rt_task_captures` and fenced `expect.rt_render_captures`. Missing or
rejected rendered evidence fails even if replay and swaps succeed. The latter
scenario enables diagnostic `rt_drop_overlay`; it is not production suppression.
That differential scenario also requires `diagnostics.rt_owner_buffer`, which
adds a D3D12 integer owner target and mirrored depth pass beside native raster
draws. The baseline and owner-enabled native repeat must have byte-identical
swapchain output before overlay omission is checked. Unsupported diagnostic
draws or targets invalidate owner completeness and keep the replacement gate
closed.
See [presented evidence](rt-material-evidence.md) for the settings, ownership,
pixel comparison and open replacement gate.

Playback replaces physical, held, and pulsed port-0 sources after it starts.
Before it starts, normal inputs still work so menus can be navigated. The UI
capture/release barrier pauses consumption and feeds neutral input while open.
The trace clock comes from `func_800028D0`, which runs once per game update
(about 30 Hz), rather than the 60 Hz VI callback or a controller poll that may
occur a variable number of times. Replay stages the decoded pad immediately
before the ROM's own held/pressed-mask derivation. The following dispatcher
verifies that pad, consumes it, and counts it only at the common epilogue. Thus
even a one-frame movie cannot finish before its button reaches a game update.

## Trace format

Traces are strict JSON Lines. All records are validated before the first replay
frame is exposed:

```jsonl
{"type":"header","format":"lambo-input-trace","version":1,"clock":"game-dispatch","ports":1}
{"type":"run","frames":90,"buttons":32768,"stick_x":0,"stick_y":0,"throttle_analog":false,"throttle":0,"brake_analog":false,"brake":0}
{"type":"end","frames":90}
```

`buttons` is the final 16-bit `OSContPad` mask; sticks are integers from -80 to
80. Pedal values are exact normalized integers from 0 to 65535 and have an
explicit analog-mode flag. The trailer total must equal the sum of positive run
lengths. Unknown fields, duplicate keys, bad ranges, unsupported versions, and
incomplete traces are rejected.

## Current oracles and limits

The native result reports process reason/status, VI and framebuffer-swap counts,
top-level state, the loader's live circuit, the applied warp or save-state
bootstrap, player-channel vehicle/speed, and replay/guest-pad progress. The
runner verifies requested warp values against both the cursor writes and the
track actually loaded, every consumed replay frame's guest-pad application, state 8,
EOF, sustained swaps, nonzero vehicle speed, and a non-empty renderer capture.
The headless renderer itself writes complete 24-bit BMPs; the runner deliberately
keeps capture validation shallow so it remains a glue script rather than a second
image parser.

There is not yet a verified lap-counter/finish oracle. Trace EOF proves the
recorded control sequence ran, not that a lap completed. A real lap recording is
the right fixture for measuring the finish-line fields; only then should a lap
assertion be added. Headless software rendering exercises display-list output,
but RT64-specific shaders, presentation, and native UI still need an optional
windowed visual run.

## Diagnostic snapshot threading

The VI callback is the sole writer of probe history. VI counts, thread counts
and report fields use independent relaxed atomics. A concurrent snapshot can
contain values from adjacent VIs; it is diagnostic and must not synchronize
input or gameplay. The result schema and field units are unchanged.

Replay configuration, failure and completion flags are atomic, so the per-VI
exit query takes no replay mutex. Unconfigured replay hooks, ownership queries
and physical analog publication also bypass that mutex. Initialization runs
before the frame loop and captures any analog channels already published.
Configured recording/playback keeps frame staging, input ownership, every-frame
verification and coherent `Status` copies under the replay mutex. Completion
continues to neutralize owned input when exit-on-end is disabled.
