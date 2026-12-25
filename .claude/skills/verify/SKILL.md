---
name: verify
description: Prove that a change to this port works by building it, playing the game with recorded input and looking at real rendered frames. Use before claiming that a change works, and before opening or merging a pull request that changes behavior.
---

# Verify a change

Passing tests are not enough for anything a player can see. No test notices a
misspelled menu label or a misplaced HUD element: a person or Claude has to
look at the frames.

## 1. Get a build that can run

The build needs the USA ROM at the repository root. In a cloud session, look for
`../automobililamborghini-recomp-assets`. If it is missing, attach
`alondero/automobililamborghini-recomp-assets` with read access, clone it beside
this repository and copy its `.z64` files here. Git ignores them. Never commit,
upload or publish a ROM.

~~~bash
bash build.sh
cmake --build build --target lambo_host_tests -j"$(nproc)"
~~~

On four cores a first build takes about 7 minutes and the tests about 4, so run
them in the background. After an edit to `src/` or `guest/`, this is enough,
and takes one to three minutes:

~~~bash
cmake --build build --target lamborghini_modern lambo_host_tests -j"$(nproc)"
~~~

Run `build.sh` again after changing generation inputs (`*.toml`, `dump.toml`,
`force_stub.txt`) or `patches/`. It resets hand edits under `lib/`.

If the ROM cannot be had, run `python tools/verify.py`, say that nothing was run
in the game, and let the pull request's ROM-backed job do it.

## 2. Pick the checks

| Change | Check |
| --- | --- |
| Any | `python tools/verify.py` |
| `src/`, `guest/`, `patches/` | `ctest --test-dir build -j4 --output-on-failure --no-tests=error` |
| Menus and settings | `python tools/show_feature.py options-menu` |
| HUD, camera, scenery, renderer, physics | `python tools/show_feature.py race` |
| Another circuit or situation | `python tools/show_feature.py scenarios/<name>.json` |
| Race flow, field size, championship, reset | `python tools/run_runtime_acceptance.py --headless` |
| Mod loading | `tools/check_mod_support.py`; see [Modding](../../../docs/modding.md) |

If no scenario reaches the changed behavior, add one. The
[harness guide](../../../docs/automation-harness.md) covers the format and how to
record input. Do not substitute a scenario that never shows the change.

Run game scenarios one at a time: the software renderer needs the whole
processor, and a starved run can hit its time limit.

## 3. Look at the evidence

Open the `evidence.png` that `show_feature.py` prints. Read every label, value and
position that the change could affect, and compare it with what was asked for.
**PASS does not cover this.** It only means that the replay finished, the logged
settings matched and the frames were not blank.

For a visual change, also make the same image from the base commit and compare.
Keep the base build outside the checkout.

## 4. Prove that a new check works

When you add or change a check, break the behavior on purpose, rebuild, and see
the check fail or the image show it. Then revert the break and run it again.

## 5. Report

Say what you ran, what you saw in the image, and what you did not check. The
software driver in the cloud cannot show GPU speed, hardware driver faults,
Windows or D3D12 behavior, ray-traced shadows, Android, Miyoo or real audio
output. Name the ones that matter to the change.
