# Testing

Use the smallest test that can answer the question. A documentation change
does not require a ROM or a graphics device. A change to generated code,
guest memory, input, audio, or rendering usually needs more than a host test.

## Test layers

RT64's aligned TMEM copy has a ROM-free differential fixture:

```sh
python -m unittest tests.test_rt64_tmem_copy -v
```

It compiles the patched load helpers and compares every TMEM byte with the
pinned byte loop, then checks texture-hash versions 1 through 5. To run the
same fixture on an Android device, use
`tests.test_rt64_tmem_copy.write_fixture(Path(output_directory))`, compile
the returned C++ file with the NDK ARM64 compiler, and include the output's
`src` directory before `lib/rt64/src` and `lib/rt64/src/contrib`. Use C++17
or newer and `-static-libstdc++`. Run the binary once without arguments for
equivalence and with `--benchmark` for isolated block-load timing.

`tests.test_rt64_tmem_hash` does the same for RT64's texture hasher: it
compares hashes from the patched and pinned code. Texture packs look textures
up by these hashes, so they must never change. Set `LAMBO_TEST_BENCHMARK=1`
to print its timings.

| Layer | Needs a ROM? | Needs generated output? | What it proves |
| --- | --- | --- | --- |
| Documentation check | No | No | Links, paths, placeholders, and required test documentation are valid. |
| Host unit tests | Usually no | Usually no | Pure config, path, input-state, codec, and policy behavior. |
| ROM-backed build tests | Yes | Yes | The current ROM and generation inputs produce the required symbols and code. |
| Headless scenario | Yes | Yes | Startup, warp, replay, input consumption, movement, swaps, and capture assertions. |
| Interactive renderer check | Yes | Yes | A real window, backend, display lists, texture packs, and visual behavior. |
| Android device check | Imported ROM on device | APK/native output | Launcher import, Vulkan driver, input, saves, and device behavior. |

## Supported commands

Run from the repository root.

~~~text
python -m pip install -r tools/requirements.txt
python tools/verify.py
~~~

This is the pull request host gate. It runs the whitespace, documentation, lint
and Python host checks at the same time, without a ROM, generated game code, a
graphics backend or a native build. CI runs the same command with `--ci`.

The Python tests run one process per module. Tests that could not run are listed
under `Not run` with what they need. A skipped test is not a passed test. To run
only that suite, use `python tools/run_host_tests.py`. For one module, use:

~~~text
python -m unittest tests.test_check_docs -v
~~~

Put new Python tests in `tests/`. Register native tests in `CMakeLists.txt`.
`tests/test_suite_wiring.py` fails when nothing runs a test file.

The decompilation progress report is regenerated and checked with:

~~~powershell
python tools/build_decompilation_progress.py
python tools/build_decompilation_progress.py --check
python -m unittest tests.test_decompilation_progress -v
~~~

The first command rewrites `docs/decompilation-progress/index.html` from the
checked-in registry, symbol table, and recompilation configuration. The check
fails when that generated interface is stale.

The branch check compares the merge base with `HEAD`, then checks staged and
unstaged edits when `--worktree` is present. Use `--base REF --head REF` for a
specific review. A clean working tree alone does not check committed changes.
CI uses `--event-file` to select the PR base, the previous push tip, or the
default branch for a newly created or force-pushed branch. A first branch push therefore
checks its changes rather than rechecking every historical file.

## Continuous integration

The Host checks workflow runs on every push and pull request. It installs
`tools/requirements.txt`, initializes the pinned RT64, Plume, RT64 shader
compiler, xxHash and RecompFrontend checkouts, fetches the pinned Android SDL
source, then runs `python tools/verify.py --ci`.

With `--ci`, a test may skip only for want of a ROM or the Android NDK. Any other
skip fails the job, so a missing compiler, JDK or submodule cannot hide a
regression. Public pull requests do not receive the private ROM. To run the SDL
tests locally, fetch SDL first:
`python -c "from scripts.build_android import fetch_dependency; fetch_dependency('SDL')"`.

Native host checks configure the port without ROM-derived output, build
`lambo_host_tests`, and run CTest. They also compile and run the production mod
menu fixture with Clang and libc++, the standard library used by Android. This
catches incomplete container-element declarations that GCC accepts. It does
not replace an Android cross-build or device check. A small Windows job builds
and runs the Win32 crash handler test, which other platforms can only skip.

Desktop release jobs build `lambo_host_tests`, run CTest, and run the headless
runtime acceptance suite before packaging. These jobs have the private ROM and
fresh generated output. Pull-request host jobs do not compile or play the full
game. Repository branch rules determine whether these checks block merging.

The Miyoo Mini release job builds the handheld package from the same private
USA ROM. It installs the pinned cross toolchain, caches N64Recomp keyed on
`miyoo/N64RECOMP_COMMIT`, builds the 32-bit PC proxy and runs a short
`LAMBO_EXIT_AT` smoke check, then cross-compiles and runs the package gates
before removing the ROM and generated output. It runs the focused Miyoo host
tests first and uploads only `AutomobiliLamborghini-miyoo.zip`. It does not
test on handheld hardware.

The ROM-backed pull request workflow closes that validation gap for Linux. It
uses the ordinary `pull_request` event and runs only for branches in this
repository. GitHub gives those runs the repository secrets needed to fetch the
ROM, so anyone who can push a branch here can run code beside the ROM and its
token. The workflow builds the PR's exact head SHA and cancels an older run when
the PR moves. A pull request that edits the workflow tests its own edit.

Fork pull requests are skipped: they receive no secrets and get no ROM-backed
result. To validate one, review its exact head diff, especially build scripts
and workflow files, then push that commit to a branch in this repository and
open a pull request from it. Do not switch the workflow to
`pull_request_target`. GitHub
[blocks that event on public repositories by default](https://docs.github.com/en/actions/reference/security/securely-using-pull_request_target),
and it would run fork code beside the ROM token.

The Linux job fetches only the USA ROM through `ROM_ASSETS_REPO` and
`ROM_ASSETS_PAT`, builds through `build.sh`, runs CTest, the headless
runtime acceptance suite, the ROM-backed Python tests and the options-menu
evidence run, deletes the ROM before packaging, and fails if the
raw ROM name appears in the archive. A successful run updates one PR comment
with a nightly.link download for the seven-day validation artifact. The
artifact is a convenience build, not a release and not a ROM distribution;
users still supply their own legally dumped ROM.

The Linux release job also fetches the [Japanese cartridge](japanese-rom.md)
and runs:

~~~text
python scripts/gen_jp_syms_toml.py --check
python tools/run_host_tests.py --require tests.test_jp_recompile --require tests.test_jp_addresses
~~~

The first command prints the ROM hashes it verified. The second fails the job
if any of those tests skip, and prints each skip with its reason. The ROM tests
need both ROMs; the recompile tests also need a
built N64Recomp and gcc. Locally they skip without them. One test needs no ROM
and runs in the host suite on every pull request: it fails when the USA symbol
table or configuration changed after the Japanese tables were generated.

The address-audit tests also check the handwritten literal inventory and
relocation-analysis rules without ROMs. With both cartridges they reproduce
`docs/japanese-address-audit.json`. Regenerate that evidence with
`python scripts/audit_jp_addresses.py` after changing its inputs or address
inventory; see [the migration limits](japanese-rom.md#handwritten-address-migration).

For dependency changes, run `python tools/apply_patches.py`. It checks that
`patches/series.txt`, the only list of dependency patches, names every patch
file once. `python tools/apply_patches.py --platform linux` applies one
platform's series; CMake configure and the build scripts run the same tool,
and CI uses it to prepare a checkout without a ROM. It refuses conflicting
changes. It builds each cumulative state of a series in a temporary index, so
an already patched checkout is recognized even where later patches rewrite
earlier ones.

~~~text
python -m unittest tests.test_apply_patches tests.test_patch_composability -v
~~~

The real-patch tests repeat preparation after each shared CMake patch,
including the complete series before and after 0042. They check source and
index preservation with staged, unstaged and untracked edits, and rejection
of conflicting early and late patch edits even when a later marker or older
composed state still matches.
The Plume configure checks also upgrade a checkout carrying the frozen first
revision of 0050 to additive patch 0051, preserving developer files and the
Git index, then configure the upgraded checkout again.
No ROM, Android SDK or device is needed; initialize `lib/rt64` first.

Skip counts depend on the environment. `ShadowCaptureTests` skips its six tests
when NumPy is unavailable. `PatchCompositionTests` skips the platform replay
and Android preparation tests without an initialized RT64 submodule. The HUD
gitlink audit additionally skips in a source archive without the top-level
`.git` metadata; in a Git
checkout, a changed RT64 pin still fails the audit. Use `python -m unittest
discover tests -v` to see each skipped test and its reason.

`python tests/test_hud_blue_bar_rom.py` pins the USA ROM instructions that emit
the blue HUD strip, which the 2D dispatcher's ROM oracle depends on. The instruction check runs when
`Automobili Lamborghini (USA).z64` is present at the repository root and skips
otherwise. It needs no generated output. CTest registers the same check as
`lambo_hud_blue_bar_rom`.

`python tests/test_car_card_rom.py` recomputes the car select card's derived
stats from the USA ROM, checks every card line fits its strip, and pins the
hook and font addresses. The ROM checks skip when the ROM is absent. CTest
registers it as `lambo_car_card_rom`.

`lambo_drive_input` runs `python tests/test_drive_input.py`, which needs no
window, running game or ROM. It pins the driver's physical-key scan codes, checks
the seeded player-one keyboard profile against the `keys[]` table in
`src/ui/lambo_frontend.cpp`, and covers the per-monitor-v2 DPI setup and the
capture path. Failure paths stub `PostMessageW`, so held-input release and
cleanup reporting are exercised without a game. It is registered on every
platform rather than only Windows, because it stubs `sys.platform` and
`ctypes.WinDLL`. See [Automated harness](automation-harness.md#windows-menu-helper)
for what the helper itself does.

For real mod loading, run `tools/check_mod_support.py` with the smoke NRM and
your USA ROM as described in [Modding](modding.md#verification-recorded-for-this-integration).
Its optional `--texture-package PATH` accepts a manifest-free RT64 `.rtz` and
checks actual mod selection plus guest boot. Every case uses a temporary
profile and forces headless mode. This covers container registration, not
rendered texture replacement. `tests/test_check_mod_support.py` checks the
runner's staging, isolation, and rejection of incomplete or skipped load logs
without a ROM.

Add `--check-api` with the rebuilt smoke package to exercise a frontend guest
import and default/persisted per-mod configuration reads. See
[the smoke package contract](modding.md#developer-smoke-package). These cases
run headlessly and do not prove rendered mod UI or native-library execution.

The native `lambo_frontend_settings` fixture works only with the virtual
controllers it attaches. It keeps physical controllers out of its own process
by setting SDL hints before SDL starts, so it passes with a gamepad connected
and needs no environment setup. Game runs are unaffected.

Its startup check loads a custom mapping for an unmapped virtual controller.
It verifies platform filtering, profile-directory precedence, player-one game
input, and release of the SDL handle after a duplicate added event.

The same fixture covers settings revision invalidation, forced opens, pending
edits and Discard after an external change. Run its executable with an isolated
data-directory argument followed by `--benchmark` to compare forced schema
checks with unchanged visible-menu refreshes; it prints both timings and scan
counts. `lambo_config_live_updates` checks every public config setter and file reload for
frontend invalidation.

`lambo_rt_sun_tasks` and `lambo_rt_sun_tasks_no_capture` exercise the immutable
capture-directory setting in separate processes. `lambo_rt_production_logging`
counts allocations in disabled renderer-result diagnostics and checks debug
log formats, cadence, full summaries and the final partial summary. These need
no ROM or GPU; admission and rendered shadows have separate coverage.

After the submodules are initialized and the ROM is present, the supported
desktop build sequence is:

~~~powershell
.\build.ps1
ctest --test-dir build --output-on-failure
~~~

Build the test fixtures explicitly before running the full CTest suite:

~~~text
cmake --build build --target lambo_host_tests --parallel 2
ctest --test-dir build --output-on-failure --no-tests=error
~~~

The aggregate includes ROM-backed fixtures when generated functions exist.
It does not enable the optional GPU probes.

On Linux:

~~~bash
bash ./build.sh
ctest --test-dir build --output-on-failure
~~~

The scripts apply dependency patches, generate ROM-derived code, configure the
port, and build lamborghini_modern. The exact generated directories are
described in Architecture. If a manual CMake invocation is needed for
diagnosis, record it in the report and also run the script path when possible.

Vendored zstd tests are disabled by default. The port's host tests remain
enabled through `BUILD_TESTING`; zstd's benchmarks and fuzzers are a separate
dependency-maintenance task. To opt in, configure with
`-DZSTD_BUILD_TESTS=ON` and build the dependency test targets before running
them. Existing build directories retain their cached choice: if an older
configuration enabled zstd tests, turn them off once with
`cmake -S . -B build -DZSTD_BUILD_TESTS=OFF`.

The `lambo_frontend_debugger_default` and `lambo_frontend_debugger_enabled`
host tests inject an RmlUi error into the real debugger with a no-render adapter.
They check logger delivery, beacon absence/visibility, inspector toggling,
shutdown, and focus/show/hide on small navigation documents. They need no ROM,
window, or GPU. They do not verify the actual rendered launcher/settings pages.

~~~powershell
cmake --build build --target lambo_frontend_debugger_tests
ctest --test-dir build -R "^lambo_frontend_debugger_" --output-on-failure
~~~

The `lambo_frontend_touch_scroll` host test feeds touch-shaped pointer events to
the menu gesture from patch 0068 over a headless RmlUi layout. It checks taps,
drag scrolling, flings, drag ownership, hover release and a list removed
mid-gesture. It needs no ROM, window, GPU or SDL. It does not touch a rendered
menu.

~~~powershell
cmake --build build --target lambo_frontend_touch_scroll_tests
ctest --test-dir build -R "^lambo_frontend_touch_scroll$" --output-on-failure
~~~

## Vulkan mapped memory

The recording VMA regression exercises production Plume map/unmap methods
without a ROM or GPU. Initialize RT64 and its nested Plume dependency first:

```sh
python -m unittest tests.test_vulkan_mapped_memory -v
python -m unittest tests.test_vulkan_texture_readback -v
python tools/apply_patches.py
python -m unittest tests.test_apply_patches tests.test_patch_composability -v
```

The texture-readback fixture compiles Plume's production Vulkan
`copyTextureRegion` against a recording boundary and checks the aspect,
buffer offset and pitch, subresource, image layout and extent. It needs no ROM
or GPU.

The separate offscreen hardware probe builds patched Plume and small shaders
with the pinned DXC. It uploads vertices, draws, copies pixels to a padded,
offset readback footprint through the production `copyTextureRegion`, waits
for GPU completion and checks the pixels and untouched padding. It changes
no game settings or saves. Windows/Linux hosts need g++; Android needs NDK 28.2.13676358 and an
authorized ADB device. For example:

```sh
python tools/run_vulkan_mapped_memory_probe.py
python tools/run_vulkan_mapped_memory_probe.py --ndk /path/to/ndk/28.2.13676358 --device ADB_SERIAL
python tools/run_vulkan_mapped_memory_probe.py --require-noncoherent
python tools/run_vulkan_mapped_memory_probe.py --ndk /path/to/ndk/28.2.13676358 --device ADB_SERIAL --require-noncoherent readback
```

`--dxc PATH` overrides the bundled host DXC. Build output stays under
`build-vulkan-mapped-memory/`; Android uses `/data/local/tmp/lambo-mapped-memory`.
Run with the Khronos validation layer installed to check API use. The probe
explicitly reports when validation is unavailable; a pixel pass alone is not
a validation pass. It prints actual memory flags and tries compatible
noncoherent types when available. A coherent-only device cannot establish
noncoherent coverage. The [patch inventory](../patches/README.md#mapped-buffer-memory)
defines range semantics and audited caller ordering; the
[device record](ANDROID.md#mapped-buffer-memory) distinguishes measured and
unverified paths.

`--require-noncoherent` requires physical upload or readback coverage and exits
with code 2 when neither is available. Use `upload`, `readback`, or `both` to
require specific directions. A normal run can pass coherent rendering while
printing `UNVERIFIED`; automation claiming noncoherent coverage must use the
requirement flag. The launcher preserves the probe's exit code, including
through adb. Enable synchronization validation with
`VK_VALIDATION_VALIDATE_SYNC=1` when the installed Khronos layer supports it.

Plume fixtures replay Plume's series from `patches/series.txt`, every
platform's entries in series order. Patch application is strict; replay errors
include the command, exit code and captured output. The real repeated-application
test also compares the fixture's Vulkan source/header bytes with the files the
production applier patched.

Mapping and invalidation failures return null after releasing any newly
acquired VMA reference. The recording fixture runs the production sunlight
upload helper to verify its existing false-on-null behavior. A failed nested
write-only map leaves earlier successful references intact. An invalidating
read map while any mapping is active aborts before a second VMA map, even on
coherent memory. Finish and flush active mappings before reading. Omitted
reads on host-visible DEFAULT invalidate the full buffer; UPLOAD/GPU_UPLOAD
retain their write-only defaults. The header and recording tests cover both
contracts. An empty written range cannot preserve dirty host bytes for a later
read remap; that non-enforceable caller caveat is documented separately.
Flush failure still stops
the process, including on device loss; see the [failure policy](../patches/README.md#mapped-buffer-memory).

## Focused checks

The CMake project registers tests whose names describe the contract. Useful
groups include:

~~~text
ctest --test-dir build -R "lambo_(portable_paths|logging_policy|config_live_updates|config_graphics_snapshot_locking)"
ctest --test-dir build -R "lambo_rom_path"
ctest --test-dir build -R "lambo_(controls|input|analog)"
ctest --test-dir build -R "lambo_(automatic_pit_stops|pit_stop_parity)"
ctest --test-dir build -R "lambo_cheats|lambo_frontend_settings"
ctest --test-dir build -R "lambo_prompt_back_action"
ctest --test-dir build -R "lambo_(native_menu_retired|quit_path)"
ctest --test-dir build -R "lambo_reset"
ctest --test-dir build -R "lambo_(menu_input_parity|menu_items_parity|native_options)"
ctest --test-dir build -R "lambo_hud_(blue_bar|dispatch_parity|bracket_pairing)"
ctest --test-dir build -R "lambo_game_flow"
ctest --test-dir build -R "lambo_vehicle_physics_parity"
ctest --test-dir build -R "lambo_race_seams|lambo_(race_camera|race_setup|wall_collision|engine_update|track_triggers|object_spawn|vehicle_motion|pace_control|route_progress|menu_screens)_parity"
ctest --test-dir build -R "lambo_car_card"
ctest --test-dir build -R "lambo_tire_display"
ctest --test-dir build -R "lambo_steering_response"
ctest --test-dir build -R "lambo_(controller_pak|startup_state_machine)"
ctest --test-dir build -R "lambo_(no_lod|track_patch|interpolation)"
ctest --test-dir build -R "lambo_rt64|lambo_audio"
ctest --test-dir build -R "lambo_frontend_frame_pump|lambo_audio_lock_scopes"
ctest --test-dir build -R "lambo_rt_sun_tasks"
ctest --test-dir build -R "lambo_hud_(texture_walk|hash_padding|rt64_contract|savestate|shift_scale|bracket_pairing)"
ctest --test-dir build -R "lambo_mods_rtz_container"
ctest --test-dir build -R "lambo_mod_menu_refresh"
ctest --test-dir build -R "lambo_mod_runtime_refresh"
ctest --test-dir build -R "lambo_sky_(projection|panorama)|lambo_camera_(projection|runtime)"
~~~

The HUD group covers producer-side display-list walking, RT64's unused-padding
hash behavior, and the reviewed RT64 dependency contract. See the [HUD texture
identity notes](HUD.md#stable-hud-texture-identities-2026-10-23) for fixture
coverage and the bounds that the producer applies.
The save-state case starts separate native processes around the real F7/F8
file I/O, covering four restart cycles for each of 1P/2P, same-process policy
changes, authored fog payloads and legacy/truncated rejection. Build
`lambo_hud_savestate_tests` before running it; the other HUD tests use
`lambo_hud_texture_walk_tests`, `lambo_hud_hash_padding_tests`,
`lambo_hud_shift_scale_tests` and `lambo_hud_bracket_pairing_tests`.

`lambo_wdc_scene_allocator` exercises the real WDC scene allocator's grow,
free, allocation-failure and reset behavior. `lambo_wdc_setup` and
`lambo_wdc_savestate` link that allocator against a fixed RDRAM arena so their
scene memory comes from the production reservation path.

The frame-pump group checks which main-thread pump phases hold the frontend
mutex (`lambo_frontend_frame_pump_lock_scopes`) and that `main.cpp` keeps the
audio pump, `SDL_PollEvent` and the driver advisory box in the unlocked phases
(`lambo_frontend_frame_pump_wiring`). `lambo_audio_lock_scopes` parks a fake SDL
resample or device close and proves the pump and the audio callbacks still get
through. It also checks that a buffer converted for a replaced device is
dropped. These are lock-scope checks; they do not measure stall time.

The graphics settings snapshot is written by the settings screen on the render
thread and read by the main-thread pump, so `src/lambo_config.cpp` copies it in
and out under one lock. The frontend mutex orders graphics writes through
renderer updates and persistence. `lambo_config_live_updates` pairs a
snapshot read with each writer round and checks the whole snapshot and the
developer-mode getter against the expected values after the round. A torn
read depends on timing, so the test can pass without the lock.
`lambo_config_graphics_snapshot_locking` checks that each snapshot access
follows the guard in the same braced scope. The test suite runs both checks
without a thread sanitizer.

`lambo_music_stream_threads` is `lambo_music_stream` built with ThreadSanitizer. It fails when
the thread that reads a song and the one that plays it touch the same memory at once. It is
only registered on Linux, where a small program built that way starts.

The complete list is the add_test list in CMakeLists.txt; keep this page
updated when a test is added or renamed. Some tests are only registered when
Python, generated functions, Windows, or an RT64 build is available.

`lambo_mod_menu_refresh` compiles the patched frontend's refresh and update
methods with UI and game-state fakes. Its `recomp::mods` fakes use the real
declarations and types from `librecomp/mods.hpp`. It checks the enabled Refresh
button, live and launcher rescanning, empty-list selection, internal list
updates, the selected pack's live and launcher toggle restrictions, and passing
the selected version to the deprecation query.
`lambo_mod_runtime_refresh` uses the real loader and temporary, original `.rtz`
and loose-package fixtures. It checks live discovery, enable/disable callbacks,
preserved selections, order and config pointers, repeated scans, and packages
that must wait for startup validation, including disabled packages present at
startup before the first Refresh. The extractor's Python tests cover braces in
comments and string/character literals. Neither native test renders replacement artwork
or plays the game.

The optional Windows D3D12 sunlight probe executes the shared kernel over
synthetic geometry, including real BLAS/TLAS and GPU readback. Configure with
`-DLAMBO_RT_GPU_TESTS=ON`, build `lambo_rt_shadow_gpu`, then run
`ctest --test-dir build -R lambo_rt_shadow_gpu --output-on-failure`. Exit 77
means skipped hardware. See [groundwork evidence](rt-shadows.md) for toolchain
and limits; this does not test native game receivers or swapchain pixels. The
probe also covers the instance masks (moving-only lamp light, remembered
scenery) and the static layer's rebuild when its snapshot changes.
`lambo_rt_shadow_cache` checks, on the host, which static scenery the shadow
cache remembers, publishes and evicts. `lambo_rt_lap_window` checks that the
lap summary counts each Workload once and keeps a lap's partial tail.

`python tools/check_rt_shadow_lap.py` drives each circuit's recorded
time-trial lap in a real D3D12 window and fails when more than 1% of race
tasks fall back to the native shadow. `--env KEY=VALUE` passes a developer
variable such as `LAMBO_RT_SHADOW_DEBUG=4`, and `--shots-every` saves window
screenshots. It needs a USA ROM build and DXR 1.1 hardware, so it is not part
of CTest.

The config test covers captured launch overrides, their precedence and bounds,
reload, and live settings. The frontend settings test covers the Low hardware
preset's staging, Apply/Discard, later manual adjustments and preservation of
unrelated settings. Neither test measures game frame times.

The optional getter benchmark runs separately from CTest:

~~~powershell
cmake --build build --target lambo_config_benchmark -j 4
./build/lambo_config_benchmark.exe ./build/benchmark-graphics.json
~~~

On Linux, omit `.exe`. Use an isolated graphics file, the same compiler and
optimisation flags, and an idle machine for comparisons. This times 3.8 million
configuration getter calls; it does not predict an FPS increase. See the
[performance audit](performance.md) for the workload and limitations.

`lambo_camera_runtime` links the production camera shims against fixed
non-default settings and synthetic word-swapped guest RAM. It covers sequence
transitions (including countdown to GO and back), race modes, all authored FOV
layouts, pause framing, and restoration of sky, backdrop, and view-cone values.
It does not prove visual framing: compare
intro and attract shots with default and non-default settings in a game build,
then enter a race and repeat the transitions. The measured tuples and current
visual evidence are in [Camera sequences](camera-sequences.md). Companion tests
also cover state changes without any intervening FOV hook.

`lambo_input_driving_assists` checks tilt direction, landscape centering,
held-angle steering, calibration retention after invalid samples, manual
steering priority, race gates, and brake override. The guest runtime test
checks the dedicated assistance hook against synthetic RAM and confirms that
the replay hook alone does not apply assists while a configured recorder still
captures the final assisted pad.
On Android, additionally check both landscape orientations, background/resume,
opening settings while tilted, a phone without sensors, braking, and finishing
a race. These hardware checks are not replaced by host tests.

`lambo_steering_response` checks steering defaults, clamping, environment
overrides, sensitivity/exponent math, sign preservation, smoothing step,
release, reversal, repeat-read and deterministic-sequence behavior, the packed
guest query ABI, and settings publication. `lambo_frontend_settings` checks the
Driving-tab round trip. `lambo_vehicle_update_parity` checks the compiled
updater at default steering settings against the independently generated
vehicle oracle. `scenarios/steering-sweep.json` replays a stick sweep; run the
executable with `LAMBO_STEERING_TRACE` and the `LAMBO_STEERING_*` overrides to
compare modes, as in [Steering response](steering.md#verification).

The Android graphics recovery instrumentation check also covers the launcher's
pre-game graphics editor at the file boundary: valid resolution/MSAA/frame-rate
writes, manual-rate validation, preservation of unknown settings, malformed JSON
refusal, atomic replacement failure behavior, temporary cleanup, and rejection
while the running game holds the graphics lock. It does not render the launcher
dialog.

The Android asset extraction check uses the installed debug APK's AssetManager
and the launcher's real extraction code in empty cache storage. It checks all
packaged runtime bytes, version refresh, cached reuse, and recovery when a font
or symbols file is missing. It requires no ROM and leaves player files alone:

~~~powershell
adb shell am instrument -w -e assetcheck 1 io.github.alondero.lamborghinirecomp.test/io.github.alondero.lamborghinirecomp.DriverImportInstrumentation
~~~

The opt-in game-boot check opens LauncherActivity and presses Play, including
its normal asset extraction. Import your supported USA ROM through the launcher
first. This uses the installed ROM, settings, saves, and selected GPU driver;
it can create logs and save data. Keep the screen unlocked and the app in the
foreground. Install both the debug APK and matching instrumentation APK
(`android/gradlew.bat -p android assembleDebug assembleDebugAndroidTest` from
the repository root). Install the instrumentation APK as described in the
[Android guide](ANDROID.md#build-locally), then run:

~~~powershell
adb shell am force-stop io.github.alondero.lamborghinirecomp
adb shell am instrument -w -e gameboot 1 -e hold_ms 45000 io.github.alondero.lamborghinirecomp.test/io.github.alondero.lamborghinirecomp.DriverImportInstrumentation
~~~

Startup has a separate 10-second timeout. `hold_ms` is the soak duration after
the game process appears, with a minimum and default of 2,000 ms. Invalid or
negative values fail. Every 500 ms the check requires the same process PID;
death or restart fails. An already-running game is rejected. The check leaves
the game running after success. Process survival does not prove font loading,
rendering, responsiveness, or gameplay; inspect logs and play on the device.
The host `test_android_game_boot.py` verifies polling duration and failure cases
with a simulated clock; it does not run Android.

`lambo_prompt_back_action` checks the settings quit confirmation's controller
contract. Its compiled fixture extracts the patch's added `PromptWindow` class
and drives `process_event` with stub RmlUi types: Back runs cancel only, other
menu actions do not, and the prompt does not hard-code a physical controller
button. The prompt itself still needs a live render context, so this is not a
played confirmation.
`tests/test_prompt_glyphs.py` reads the resolver's glyph names from
`patches/0101-recompfrontend-prompt-glyphs.patch` and checks that every
PromptFont character the resolver can return exists in
`assets/frontend/promptfont/promptfont.ttf`, so it also passes before the
dependency patches are applied.
`lambo_prompts` covers default and remapped profiles, two bindings, unbound
inputs, grouped C buttons and stick directions, duplicate stick signs, fixed
Select, mouse and quick-race navigation prompts, Apply/Back remaps, Xbox,
PlayStation, Switch and generic glyph sets, hot swap, disconnect, brand
override, vendor detection for Steam Deck and N64, shared keyboard/pad last
device, controller-only keyboard profiles and stick-drift rejection. `lambo_showroom_layout`,
`lambo_quick_race_layout` and `lambo_race_hud_layout` load PromptFont and lay
out plain names ("Left Shift", "Not set") and four separate glyphs. Physical
pads and a played showroom or pit stop remain the manual check.
`lambo_frontend_settings_tests` covers the binding side: that the pressing
controller's default and remapped Back both produce the Back menu action, and
that a prompt revision change refreshes the settings descriptions. A controller
playthrough is still the only way to confirm the prompt visually.
The same fixture checks the menu-opening query used for hidden settings
refresh: Escape, both menu bindings, remapping, single-player and multiplayer
profile resolution, unknown devices, and unrelated gameplay inputs. It also
checks keyboard menu-action seeding, exact F15/F16/F17 migration, custom-key
preservation, physical-key translation, and suppression of unbound canonical
menu keys. `tests/test_keyboard_menu_actions_patch.py` checks the dependency
patch that keeps keyboard menu rows visible and preserves menu actions when
multiplayer keyboard gameplay mappings are cleared. Pass an
isolated data directory followed by `--benchmark` to measure the old and new
refresh triggers instead of running assertions. `lambo_fog_benchmark` is a
separate opt-in target for correction-table lookup cost. These measurements
do not replace a rendered menu or fog check; see [Performance](performance.md).

`lambo_rain_benchmark` is the opt-in rain producer measurement. It times
decode, coverage and puddles against the frozen `e053389` copy in
`tests/rain_reference.h`, then whole producer frames with allocation counts:

~~~text
cmake --build build --target lambo_rain_benchmark
build/lambo_rain_benchmark
~~~

It uses synthetic segments and does not measure rendering or game FPS.

The opt-in synthesized visibility-row benchmark compares rebuilding a row with
re-reading the inputs a safe cache check would need:

~~~powershell
cmake --build build --target lambo_no_lod_row_benchmark -j 4
./build/lambo_no_lod_row_benchmark.exe
~~~

It keeps the whole track in the CPU cache, so it bounds the possible saving
rather than predicting in-game cost. See the
[no_lod audit](no_lod_audit.md#14-addendum-2026-10-29-synthesized-row-caching-measured-not-adopted).

The [physics rate](physics-rate.md) has a test against the 30 Hz result, and a
comparison in the real game that needs a build and the USA ROM:

~~~text
ctest --test-dir build -R "lambo_physics" --output-on-failure
python tools/compare_physics_rates.py
~~~

The [game rate](native-tick-rate.md) has the same two kinds of checks, and one that races on
all six circuits for about ten minutes:

~~~text
ctest --test-dir build -R lambo_native_tick_rate --output-on-failure
python tools/compare_physics_rates.py --native
python tools/verify_native_ticks.py
~~~

## Feature evidence

`python tools/show_feature.py --list` names the features that have a scenario, with
the source files and page to read first. With a build and the USA ROM,
`python tools/show_feature.py options-menu` plays the game to that feature,
checks the result and joins its frames into one `evidence.png`. Attach that image to
a pull request that changes the feature. To cover another feature, add a scenario
and an entry in the script, or pass the path of any scenario.

Look at the image. PASS means that the replay and log checks passed and that the
frames exist and are not blank. It does not check text, layout or colour.

On Linux the frames come from RT64 on a private virtual display with Mesa's
software Vulkan driver, so this needs no GPU, window or desktop session. Install
the two packages with `sudo apt-get install -y xvfb mesa-vulkan-drivers`. A run takes
one to two minutes on four cores. It says nothing about GPU speed or about how
a hardware driver behaves. `--renderer software` uses the 320x240 reference
renderer instead, which is the only choice on Windows. It does not draw menus,
text or the HUD, so it is no evidence for them.

## End-to-end scenario

After a successful build, run the checked-in headless smoke scenario:

~~~bash
python tools/run_game_scenario.py scenarios/harness-smoke.json
~~~

It uses a developer warp and a recorded input trace. It checks startup,
replay completion, guest input consumption, vehicle movement, frame swaps, and
capture output. Replay reaching end-of-file only proves that input was
consumed; it does not prove that a lap was completed.

The interactive smoke scenario uses the RT64 presenter:

~~~bash
python tools/run_game_scenario.py scenarios/frontend-rt64-smoke.json
python tools/run_game_scenario.py scenarios/sky-turning-smoke.json
python tools/run_game_scenario.py scenarios/rt-sun-provenance.json
python tools/run_game_scenario.py scenarios/menu-to-race-smoke.json
~~~

It needs a display and a working graphics backend. On Linux without a display,
put `xvfb-run -a -s "-screen 0 1600x900x24"` before the command; the software
Vulkan driver above is enough. A slow machine can reach a scenario's `max_vis`
limit before its replay ends, which is not a game failure.

## Android presentation lifecycle

Run the production-boundary checks without a ROM or GPU:

~~~text
python tools/apply_patches.py
python tools/run_host_tests.py --require tests.test_patch_composability --require tests.test_android_sdl_surface --require tests.test_vulkan_swapchain --require tests.test_android_presentation_lifecycle --require tests.test_android_activity_lifecycle
~~~

The required modules need initialized dependencies, pinned SDL, GCC/G++, CMake and a JDK;
the runner fails if one skips. SDL callback tests execute the generation publisher
and retained snapshot API, including same-pointer replacement and balanced ownership.
The Plume fixture models stale native generations, surface and chain failures,
zero dimensions, repeated loss, timeout/not-ready acquire, changed presentation
modes and unavailable-surface shutdown. RT64's actual acquisition method must
skip timeout/not-ready frames without a drain or new swap chain; its resize method
must retain framebuffers and semaphores if draining fails. The recording boundary
rejects retirement before submitted work completes. A fixture also invokes the real
`PresentQueue` destructor: successful or device-lost drains permit cleanup, while
other failures must preserve its presentation objects through automatic member teardown.
Plume's destructor is checked after host-memory and device-memory errors on both
desktop and Android paths. Repeated drain/timing failures require bounded logs,
and failed drains must suppress refresh queries. Recovery log checks require one
diagnostic per distinct reason/result. The runtime clock test checks frozen time, duplicate
events, concurrent readers and elapsed time after resume. A recording clock/queue
executes the production timer loop: foreground deadlines require one timed wait
and no added sleep, and pause/resume re-waits the remaining guest deadline. The native
`lambo_audio_recovery_tests` fixture checks discarded PCM and resumed submission.

These tests do not cover `Application::end()` or subsequent uploader, texture-cache,
allocator and device destruction. They do not establish safe application-wide
shutdown after an unknown-completion drain failure. They also do not run the guest,
Android compositor, Vulkan validation layer or
frontend drawing hook. Build with `python scripts/build_android.py`, recording
toolchain, ROM SHA-256 and generation freshness, then use the manual
[device matrix](ANDROID.md#native-surface-recovery). Keep screenshots and logs
under ignored `artifacts/`; report missing device/driver coverage explicitly.

## ROM and generated-output rules

- The local audit input was a 4 MiB North American USA ROM with SHA-256
  `CAB2467684A58BC19C787423D704A961AA497629763367D9FE691172DE58591C`.
  This identifies the test input; it is not a ROM download or a release
  requirement for players.
- The Japanese recompile tests use an 8 MiB *Super Speed Race 64 (Japan)*
  ROM with SHA-256
  `06C9C992014DA5982E747117C690C1590A011C0C6756B0522DF126366BF8B9A1`.
  The port does not run it yet.
- A ROM-backed test must record the ROM identity or SHA-256 in its report.
- A test that uses RecompiledFuncs/ must say whether those files were freshly
  generated.
- A test that uses an RT64 backend must record the operating system and backend.
- A failure caused by missing submodules, missing ROM, missing toolchain, or no
  display is a skipped prerequisite, not a passing test.
- Never add a copyrighted ROM to a fixture or to a CI artifact.

Do not treat a missing ROM, generated output, submodule, display, or device as
a passing test. Record the missing prerequisite in the issue or pull request.

## Test report minimum

Record the commit, OS, compiler, backend, ROM identity/hash when applicable,
exact command, result, logs, generated-file state, and known limitations.
Link the report from an investigation or pull request when the result is
important enough to guide future work.

## Configurable race fields

After the supported USA build, run:

~~~text
ctest --test-dir build -R "lambo_race_field|lambo_config|lambo_frontend_settings"
python tools/check_race_field.py --cars 16 --circuit 1 --reverse 0 --mode 3
python tools/check_field_championship.py artifacts/race-fields/<run>/race.lstate
~~~

The ROM-backed host fixture executes the generated championship standings
initializer for 2-16 racers across six rounds. The game check boots a fresh race,
drives the replay, then checks every car's body, movement and ranking from a v2
snapshot. Use circuits 1-6, reverse 0/1 and modes 1-3 to vary coverage. Captures,
ROM-derived snapshots and logs remain in ignored artifacts/race-fields.
This movement check alone does not prove collision spacing or correct pixels.
The championship check requires a snapshot recorded in championship mode 3. It takes
the sixteen-car snapshot from the previous command,
injects controlled finishing positions, advances the native results and standings
screens, and checks the next round's count, roster and cumulative points while
the next-session setting is two. It does not prove natural race completion.
Add `--render` to inspect those screens in the RT64 window.

## Runtime acceptance suite

After the supported build and the test-fixture build, run:

~~~text
python tools/run_runtime_acceptance.py --headless
python tools/run_runtime_acceptance.py
~~~

Both commands run the native minimap/rank-emitter, reset-safety and Quit-path
fixtures. They boot fresh 2-, 6- and 16-car races. The sixteen-car run uses mode
3; its own snapshot supplies two championship progression checks with player
places 10 and 16. Those checks retain the roster and accumulated points in the
next round. They inject finish positions rather than waiting for a natural
finish. Add `--native-ticks` for races on all six circuits at a
[game rate](native-tick-rate.md) of 60. They take about seven minutes, so CI leaves them out
and the report names them as not run. Headless result captures provide evidence for inspection, not a pixel
equivalence assertion.

The second command also needs a display and a working RT64 backend. It runs
`scenarios/launcher-quit.json` and `scenarios/repeated-reset.json`. The opt-in
`LAMBO_UI_ACCEPTANCE` driver clicks the actual RmlUi header elements and shared
confirmation buttons on the presentation thread. It cancels a race reset,
confirms a reset from the race, then confirms another from the live title
screen in the same process. The scenarios require the corresponding guest
transition logs and title completion; reaching a timeout or VI limit cannot
substitute for that evidence. They exercise callbacks and runtime transitions,
not physical-controller navigation or button placement. Reset completion needs
a newer guest title sample after the game thread consumes each request; the
pre-reset title snapshot cannot satisfy a later reset.

`scenarios/quick-race.json` uses the same driver to press the keys of the
[quick race](quick-race.md) page, once from the launcher and once during a race.

`scenarios/frontend-pages.json` sets the driver to `pages`: it opens each page of the
launcher in turn, so that `tools/show_feature.py` can take a picture of it.

These play whole races and compare the cars update for update. They need a built game and
the USA ROM, and are not part of the suite:

| Command | What it checks | Time |
| --- | --- | --- |
| `python tools/verify_ghosts.py` | [Ghosts](ghosts-and-replay.md) drive the saved lap and change nothing. | 2 minutes |
| `python tools/verify_native_ticks.py` | Races on all six circuits at each [game rate](native-tick-rate.md). | 10 minutes |
| `python tools/verify_replay.py` | The [replay](ghosts-and-replay.md) shows the race as it was, and the race goes on unchanged. | 1 minute |
| `python tools/verify_mirrored_race.py` | The [mirrored](race-modes.md) picture, steering and display. Opens a window. | 1 minute |
| `python tools/verify_ai_modes.py` | The pace and skill of the [computer drivers](rivals.md). | 30 minutes |

Reviewers assess whether the scenarios exercise the behavior requested by the
change, including its transitions and boundary cases. Passing existing
scenarios does not establish coverage for a new requirement.

Use `--exe PATH --build-dir PATH` to select a build explicitly. The suite
writes a JSON report under ignored `artifacts/runtime-acceptance/`, recording
the commit, operating system, compiler, generated-file presence, executable
and ROM hashes, backend diagnostics, completed cases and rendered cases
omitted by `--headless`. Generation freshness must come from the supported
build record; the runner does not infer it from file presence. Each game run
keeps its own isolated
configuration, logs, snapshots and captures. Runtime and visual acceptance
remain separate from the Python runner's tests with fake game processes.
