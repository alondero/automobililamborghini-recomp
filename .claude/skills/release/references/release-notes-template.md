# Release notes template

Skeleton for the body of a release. Replace `<PLACEHOLDER>` text with real
content. The section order below matches the shape of v0.11.0 and v0.11.1, the
two most recent published releases. Keep it so readers comparing releases can
scan them in parallel. Older releases used a different shape; see
`references/prior-release-format.md` for those.

```markdown
## <HEADLINE>

<One-paragraph headline: what is THE big user-facing change since the previous
release? Name the release and the feature, and quantify it where you can — the
number of course variants, the number of fixes, the number of new build knobs.
End with "There's still glitches so please report issues you find." — that
line is in every recent release.>

**You must supply your own legally dumped North American USA ROM. No ROM or
private save is included. The HD texture pack is an optional, separate
download.**

### <FEATURE SECTION>

<One section per headline feature. Lead with the user benefit, then the
mechanism. Name the implementation when it is not obvious (patch number, source
file, docs page) and link the pull request or issue.>

### <SECOND FEATURE SECTION>

...

### What's not done yet

- **<Short title>.** <What is still open, the issue number, and the
  mitigation.>

If you find a crash, please open an issue with the output window text (or the
`crash-*.txt` dump if the native handler caught it), the build provenance
below, and the approximate in-game location.

### Download and play

- **Windows x64:** extract `lamborghini-recomp-<VERSION>-windows-x64.zip`, keep
  the DLLs and `assets/` beside `lamborghini_modern.exe`, add your USA ROM,
  then run the executable.
- **Linux x64:** extract `lamborghini-recomp-<VERSION>-linux-x64.tar.gz`, add
  your USA ROM, then run `./lamborghini_modern`. SDL2, FreeType and a working
  Vulkan driver are required.
- **Android 9+ ARM64, experimental:** install
  `lamborghini-recomp-<VERSION>-android-arm64.apk` and import your USA ROM
  through the app. Device and driver limits remain.
- **Miyoo Mini, experimental:** download `AutomobiliLamborghini-miyoo.zip` and
  follow the [Miyoo Mini guide](https://github.com/alondero/automobililamborghini-recomp/blob/<TAG>/docs/MIYOO.md)
  to copy the package and your USA ROM to the SD card. Device verification
  remains partial.
- **PS5, experimental:** for consoles that can already run homebrew. Follow the
  [PS5 guide](https://github.com/alondero/automobililamborghini-recomp/blob/<TAG>/docs/PS5.md)
  to copy `lamborghini-recomp-<VERSION>-ps5.zip` and your USA ROM. It includes
  the HD texture pack, turned off.

This release also attaches `lambo_jp_weather.nrm`, the JP weather
<MOD_VERSION> package. It needs port <MIN_VERSION> or newer, so install it
from **Mods > Install Mods** on desktop before choosing Play. The latest full
HD texture pack remains <PACK_TAG> from the [texture-pack project] and is not
bundled here.

### Build, verification and credits

Built from release commit `<SHORT_SHA>` on `main` (<YYYY-MM-DD>) through [the
release workflow](https://github.com/alondero/automobililamborghini-recomp/actions/runs/<RUN_ID>).
<What stands between the last merged gameplay pull request and this tag, for
example the commit that sets the CMake project version.>

Thanks to the N64Recomp, N64ModernRuntime, RecompFrontend and RT64
contributors, and <credits>.
```

## Section names used in recent releases

Pick from this list — do not invent new names without a good reason:

- **World Driver Championship tracks**
- **Weather and night rendering**
- **Launcher and first run**
- **Build, dependency and CI**
- **Documentation and player guides**
- **Performance and profiling**
- **Track Lab and mods**

## Tone notes

- Lead each bullet with the user benefit, then the mechanism.
- Quantify with concrete numbers (58 course variants, 76 matching buffers,
  28.2% less elapsed time) — much better than "improved performance".
- Inline code names (`LAMBO_ENGINE_AUDIO`, `--game`) without prose
  explanation; experienced users know.
- Cite issues and pull requests as `**#N / PR #N**` — GitHub auto-links both
  numbers.
- Say what is not verified. A claim that was not measured in this cycle belongs
  under "What's not done yet", not in a feature section.
- The HD texture pack is optional and separate. Never imply it ships inside the
  platform archives.
