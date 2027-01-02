# Debugging

Start with a reproducible symptom. Keep the player-facing report short, then
collect developer evidence only when it can distinguish layers.

## Frontend RmlUi debugger

The frontend debugger is disabled by default, including its red diagnostic
beacon. UI diagnostics still reach the normal system logger. To enable the
inspector, quit the game, set `"debug_mode": true` in `general.json` in the
[configuration directory](configuration.md#where-files-live), and restart.
Preserve the other fields in that file. F8 toggles the inspector; UI diagnostics
can also display its beacon. Set the value back to `false` and restart to disable
it. The option is hidden from normal settings and is sampled when the frontend
starts. This is separate from the port's Debug-tab developer overlay.

## First checks

1. Confirm the supported USA ROM and do not replace a save file while the game
   or an emulator has it open.
2. Reproduce once with the default configuration.
3. Record the OS, release or commit, graphics backend, controller type, and
   whether a texture pack or track patch is enabled.
4. Capture the session log and the exact steps.
5. If the failure is deterministic, use the smallest warp or scenario that
   still reproduces it.

## Logs and crash evidence

The normal log level keeps warnings and errors. Use --verbose or
--log-level=debug for a report. --console mirrors the selected output to a
console; it does not by itself enable debug logging.

Logs are stored in the application state directory:

- Windows: %LOCALAPPDATA%/LamborghiniRecomp/logs
- Linux: $XDG_STATE_HOME/LamborghiniRecomp/logs, or
  ~/.local/state/LamborghiniRecomp/logs
- portable mode: a logs directory beside the executable
- LAMBO_LOG_DIR overrides the log directory

A crash report is in the crashes directory beside the logs. For an access
violation on Windows it names the address that could not be used: one near zero
is a null pointer.

When the graphics device is lost, or the graphics driver cannot give the game
memory to write to, the game logs a [gpu] error, saves, shows a message and
ends with status 2. On D3D12 the error names the removed reason, the graphics
card and its driver. DEVICE_HUNG, DEVICE_RESET and INVALID_CALL point at
commands from the game; DEVICE_REMOVED and DRIVER_INTERNAL_ERROR point at the
driver or the card. Windows Event Viewer may hold a matching Display entry. A
[gpu] error about Close or a full descriptor heap shortly before it is the
likely cause.

Do not paste private machine paths, ROM contents, or credentials into a public
issue. Redact only the path; keep the file name, backend, error text, and
timing.

## Useful runtime controls

The normal settings overlay opens with Esc, F1, or the controller menu button.
For development, the chord Ctrl+Shift+1 through Ctrl+Shift+6 selects a race
after boot. The environment form is:

~~~text
LAMBO_WARP=circuit[:laps[:car[:players]]]
LAMBO_WARP_DIFFICULTY=0|1
~~~

These are developer paths. They are not a player save or a supported custom
race feature.

The harness can run without a visible window:

~~~bash
python tools/run_game_scenario.py scenarios/harness-smoke.json
~~~

Use a copy of the configuration and Controller Pak when narrowing a save or
settings problem. The harness isolates its own state when the scenario asks it
to do so.

## Layered investigation

Use this order when the symptom is unclear:

~~~text
player symptom
  -> log and configuration
  -> host event/input or file boundary
  -> runtime queue/thread boundary
  -> guest address/layout or recompiled function
  -> renderer/audio backend
~~~

Do not infer an owner from a function name. Confirm it with source, a
watchpoint, a display-list capture, a test, or a repeatable log.

## Optional ares comparison

ares is an external N64 emulator, not a repository dependency. It is not
shipped with this project. A live comparison requires a separately installed
ares build, the same legal ROM, and the scripts in `tools/emu_instrumentation`,
which launch the Windows build of ares.
No live ares comparison is part of the repository's default verification. Do
not claim emulator parity without a capture from the same ROM and version.

When available, compare one narrow fact at a time: a guest-memory write,
controller buffer, VI state, display list, or save transaction. Record the
emulator version, ROM hash, address/units, and result in the relevant issue,
pull request, or subsystem page. Do not copy a conclusion from another port
without repeating the measurement.

## Common failure classes

| Symptom | First boundary to inspect |
| --- | --- |
| Configure fails before compilation | Submodule state, applied patch series, compiler, CMake generator, and the ROM path used by the generator. |
| Missing RecompiledFuncs or audio source | Re-run the script after placing the matching ROM. Do not create an empty generated directory. |
| Black screen or device loss | Backend selection, driver version, RT64 log, and whether the chosen backend is supported on that platform. |
| Controls work in the menu but not in a race | Frontend profile assignment, final input buffer, game state, and player count. |
| Save is not visible in another emulator | Container format, Controller Pak port, file ownership, and whether both programs were open. |
| A track correction changes unrelated geometry | Track patch identity/baseline guard, package contents, and sparse row validation. |
| A visual difference appears after a FOV change | View-cone culling, projection policy, and the matching renderer patch. |

## Reproducible report template

Use this shape in an issue or pull request while an investigation is active.
When the result is settled, move the lasting invariant, test, or limitation to
the relevant subsystem page.

~~~text
Question:
Commit:
OS/compiler/backend:
ROM identity/hash:
Inputs and configuration:
Observation:
Hypothesis:
Falsification test:
Result:
Remaining uncertainty:
Follow-up owner:
~~~

An investigation may end with "unknown". That is more useful than a confident
claim without a measurement.

## Race-field snapshot layout

Developer save-states now use LMBOSTAT v2. They store the low 8 MiB followed by
0x24000 bytes from the relocated race tables at 0x80900000. Recreate older v1
snapshots from a fresh race; regular game progress and Controller Pak saves are
unaffected. Track Lab accepts both versions for its low-memory track inspection.

F7 copies guest RAM at the frame boundary and returns before the file is
written; a worker publishes the completed image with a temporary file and
atomic rename. Exit paths that use `_Exit` flush queued snapshots first, so the
file is complete when the process ends. Debug logs record the snapshot copy and
on-disk write durations.

World Driver Championship scene lists live in the extended recomp heap, outside
the snapshot. Installation records the catalog position in spare Circuit 1
vertex memory already covered by the snapshot. A load validates that position
against immutable imported road geometry, with a geometry search for older
snapshots, and rebuilds those lists from the enabled catalog. The same spare
memory preserves the stock minimap so a cold load can restore it when the race
ends. If the catalog is missing or the course cannot be identified, the imported
scene lists are retired rather than reusing process-local heap pointers. The
snapshot format is unchanged.

Crash symbols are parsed and sorted on a low-priority background thread after
the handlers are installed. The handler only reads the published table; a crash
before the load finishes still produces a dump with raw N64 PCs.

RT task captures use schema 3 and a contiguous 0x924000-byte RAM image, including
the relocated object and camera tables. The inspector still accepts historical
schema 2 captures. See [race fields](race-fields.md) for ownership and checks.
