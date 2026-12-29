# Working notes for coding agents

Read [CONTRIBUTING.md](CONTRIBUTING.md) and the
[documentation map](docs/README.md) before changing the project.

## Project facts

- The supported input is the North American USA ROM. The Japanese ROM is
  experimental and not linked yet; see [docs/japanese-rom.md](docs/japanese-rom.md).
  Rerun `scripts/gen_jp_syms_toml.py` after changing USA symbols, patch lists,
  or `decompilation.toml`.
- The build runs N64Recomp and RSPRecomp, then compiles generated output with
  the hand-written port, N64ModernRuntime, RT64, and RecompFrontend.
- `RecompiledFuncs/` and `src/aspMain.cpp` are generated and ignored. Never
  edit them. Change the checked-in generation inputs or hand-written hooks.
- `build.ps1`, `build.sh`, and `scripts/build_android.py` define the supported
  build sequence. `patches/series.txt` is the only list of dependency patches
  and their order; every build path applies it with `tools/apply_patches.py`.
  `patches/README.md` explains each patch.

## Editing rules

- Verify claims against current source, tests, fixtures, or measurements.
  Mark an unverified claim instead of presenting it as fact.
- Guest memory is emulated N64 RAM with fixed layouts and byte order. Preserve
  address, width, units, owner, timing, and failure behavior at every bridge.
- In `guest/`, use names, not addresses, offsets or `func_` symbols. An unknown
  stays unknown and is listed. See [docs/guest-naming.md](docs/guest-naming.md).
- Keep game-specific behavior in the port. Keep reusable dependency or
  renderer behavior in a reviewable patch and compare it with upstream.
- Player documentation uses short sentences and avoids internal terms unless
  they are needed to solve a player problem.
- AI tools may help draft code and reasoning. The source, tests, and reviewed
  pull request are the project record.

## Verification

Run the smallest relevant test while working. Before every push, run the same
gate as CI (about 30 seconds, no ROM or build needed):

~~~text
python -m pip install -r tools/requirements.txt
python tools/verify.py
~~~

That gate never runs the game. For a change in behavior, use the `verify` skill
(`.claude/skills/verify/SKILL.md`): it builds the port, plays it in a cloud
container and produces frames that you must look at.

Do not claim a build, game run, visual check, or reference-project playthrough
unless it was actually performed. Do not commit ROM data or generated output.
See [docs/SECURITY.md](docs/SECURITY.md) for what else to protect.

## Commits and pull requests

- Leave session links, including the `Claude-Session` trailer, out of commits,
  pull requests and comments.
- Claude may merge a pull request that it opened once every check has passed on
  the exact head commit and no review comment is open. Other people's pull
  requests are for the maintainer to merge.
