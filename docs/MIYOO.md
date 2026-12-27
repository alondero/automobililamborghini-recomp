# Miyoo Mini

Status: experimental. The game runs at a steady 30 frames per second on a real
Miyoo Mini with Onion (see [What has been checked](#what-has-been-checked)).
Other Miyoo models and other systems are **unverified**.

This is a separate build of the stock USA game for the Miyoo Mini family of
handhelds. It has no GPU, so it draws with a software renderer. It does not
include the desktop port's enhancements: no widescreen, high frame rate,
texture packs, mods, or extra menus. It is one player only.

## Install

You need your own Automobili Lamborghini (USA) cartridge dump. The zip holds
no game data.

1. Download `AutomobiliLamborghini-miyoo.zip` from the
   [Releases page](https://github.com/alondero/automobililamborghini-recomp/releases/latest).
2. Put the Miyoo's SD card in your computer.
3. Unzip `AutomobiliLamborghini-miyoo.zip`.
4. Copy the folders your system uses to the root of the card and merge them
   with the folders already there. Onion uses `App` and `Roms`. MinUI uses
   `App`, `Emus` and `Roms`. Allium uses `App` and `Apps`. The stock system
   and spruce use `App`.
5. Copy your ROM to `App/AutomobiliLamborghini/rom.z64`. A `.z64`, `.v64` or
   `.n64` dump works once renamed.
6. Put the card back and start **Automobili Lamborghini** from Apps (Onion
   also lists it under Ports).

The game checks the ROM and refuses any other version. The first start takes
longer while it checks.

## Controls

| Miyoo | Game |
| --- | --- |
| D-pad | Steer and move through menus |
| A | Accelerate, confirm |
| B | Brake, back |
| L2 | Accelerate (second button) |
| X, Y, R2 | Camera buttons |
| L1, R1 | L and R |
| START | Pause |
| SELECT held + D-pad | The N64 D-pad |
| MENU | Handheld menu: save states, controls, exit |

## Saves

The game saves to an emulated Controller Pak in port 1. The file is
`App/AutomobiliLamborghini/data/mempak.mpk`. It is written shortly after the
game changes it and again on exit. Rumble is not available.

The log of the last session is `App/AutomobiliLamborghini/data/console.log`.
Attach it to a bug report.

## How the build differs from the desktop port

| Part | Desktop | Miyoo |
| --- | --- | --- |
| Recompiler inputs | `lamborghini.us.toml` with enhancement patches | `scripts/gen_miyoo_recomp.py`: the same symbols, two hooks, no enhancement patches |
| Runtime | N64ModernRuntime | `miyoo/hh`, vendored from miyoo64 |
| Renderer | RT64 on a GPU | Software renderer in `miyoo/hh/gfx` |
| Functions replaced by guest C | Yes | Retail bodies recompiled from the ROM |

The two hooks are host requirements, not enhancements. One lets the boot
thread's polling loop wait for an event, because threads here switch only
when one waits. The other holds the race load until queued menu frames have
drawn, because the load overwrites data those frames still use and a host
reads the cartridge at once.

`miyoo/hh/hh_lambo.c` holds the game-specific bridges: the controller and
Controller Pak answers, the private video-interface state the game keeps, and
the audio player registration.

The runtime in `miyoo/` comes from
[miyoo64](https://github.com/mr-finster/miyoo64) (MIT, release 1.7.0, commit
`459dc642`), from its Dr. Mario 64 port. Its licence is `miyoo/LICENSE.miyoo64`. Changes made
here are under this repository's licence. The zip carries both, and N64Recomp's,
in `App/AutomobiliLamborghini/licenses`.

## Performance work

The game runs its logic 30 times a second, so one frame has 33.3 ms. These
changes cut the work per frame. None of them changes the picture or the game.

- **Registers.** `scripts/opt_miyoo_recomp.py` runs after N64Recomp. It works
  out which MIPS registers each function really passes to its callers and
  callees, and turns the rest into C locals. Registers are 32 bits wide here.
  The ten libultra functions that need 64-bit registers are written by hand in
  `miyoo/hh/hh_mips64.c`. The pass accepts only a list of known 32-bit register
  writes. It stops with an error on any other write or unknown statement.
- **Frame queue.** `miyoo/hh/gfx/gfx_frameq.h` records triangle draws, then
  both cores draw them, each on its own rows. The order on every row is
  unchanged.
- **Span loops.** The game uses clamped textures with sizes such as 31x32.
  They get a copy padded to a power of two, so the fast loops can draw them.
  Draws without a depth test use the fast loops too.
- **Row functions.** From miyoo64 1.7.0. Common kinds of triangle and 2D row
  have a function of their own, which draws four pixels at a time and skips rows
  hidden behind nearer ones. They draw the same pixels.
- **Gamma correction.** On a 640x480 screen the present thread corrects the
  picture while it doubles it. On a larger panel, or with `LAMBO_PRESCOPY=1`
  or `LAMBO_FILL=1`, the game thread still does it.

These are **simulated** times for a 1.2 GHz Cortex-A7, from instruction counts
under `qemu-arm` and a simple timing and cache model. They predate the 1.7.0 row
functions. The model is not in this repository. For times from a device, see
[What has been checked](#what-has-been-checked).

| Scene | Main core before | Main core now | Second core now | Main core speedup |
| --- | --- | --- | --- | --- |
| Starting grid | 27.3 ms | 15.9 ms | 13.1 ms | 1.7x |
| Mid race | 24.9 ms | 13.6 ms | 14.7 ms | 1.8x |

On one core the total work fell less: from 32.8 to 27.0 ms in mid race. Much
of the gain comes from using the second core. The recompiled game code fell
from about 3 ms to 1.2 ms. It was never the main cost; the software renderer
is.

`LAMBO_STATEHASH` prints a hash of N64 memory and of the picture. The original
and changed builds printed the same hashes at every sample compared: an arcade
race to interrupt 6500 on the 32-bit PC build, the same race to interrupt 4000
on the ARM build with two threads, and a Pro series race start to interrupt
2900 on the ARM build. The doubled, gamma-corrected screen also matched in 23
dumps.

`miyoo/tools/smoke_arm.sh <build dir>` repeats a shorter comparison. It runs
the ARM build under `qemu-arm` from boot into a race, with the queue on, off
and mixed, without padding, and with one drawing thread. Every run must match
the others and the PC build. The release workflow runs it before it uploads
the package. Pull request checks do not build the Miyoo package.

60 frames per second is not implemented. It needs a second, interpolated
picture for each game step. By the same model, two pictures would take about
26 ms of the 33.3 ms if both cores shared the work evenly.

## Build

The build needs Linux or WSL, Python 3 with numpy, `cmake`, a host compiler,
and the Miyoo Mini cross toolchain
([shauninman/miyoomini-toolchain-buildroot](https://github.com/shauninman/miyoomini-toolchain-buildroot),
release v0.0.3) unpacked at `/opt/miyoomini-toolchain`. Set `MIYOO_TOOLCHAIN`
for another location.

~~~sh
miyoo/tools/setup.sh <build dir> <rom>
miyoo/tools/build_miyoo.sh <build dir> <output zip>
~~~

`setup.sh` builds N64Recomp at the commit in `miyoo/N64RECOMP_COMMIT`, checks
the ROM, and writes the recompiled and optimized C into the build directory. That C is made
from the ROM. Keep the build directory outside the repository.

`build_miyoo.sh` cross-compiles, then refuses to make the zip unless the
shipped files contain no ROM data (`miyoo/tools/leak_scan.py`), no host paths,
and only the listed files. The leak scan takes several minutes. Set
`HH_VERSION` when git cannot read the checkout, as with a Windows worktree
opened from WSL.

The release workflow also runs this build in its `build-miyoo` job. It installs
the pinned cross toolchain, caches N64Recomp, runs the gates and a short 32-bit
PC smoke run, then publishes `AutomobiliLamborghini-miyoo.zip`. It removes the
ROM and generated output before uploading the package.

A 32-bit PC build of the same sources runs without a device and is the
fastest way to test a change:

~~~sh
cd <build dir>
make -f <repo>/miyoo/hh/Makefile.handheld GEN=gen PLAT=pc
LAMBO_ROM=rom.z64 LAMBO_NOPACE=1 LAMBO_EXIT_AT=3900 LAMBO_DUMP=frames \
  LAMBO_PADSCRIPT=560:s,570:,700:a,710: build/hh-pc/lamborghini
~~~

`LAMBO_EXIT_AT` stops after that many video interrupts. `LAMBO_DUMP` writes
frames as PPM images. `LAMBO_PADSCRIPT` presses keys at given interrupt
counts. `LAMBO_NOPACE=1` runs as fast as the host allows.

### Runtime knobs

On the device, test knobs can be placed in
`App/AutomobiliLamborghini/data/debug.cfg` as `name=value` lines (a lowercase
name sets `LAMBO_<NAME>`; the full `LAMBO_NAME=value` form also works). On the
PC build, set them in the environment.

| Knob | Purpose |
| --- | --- |
| `LAMBO_ROM` | Path to the ROM file (PC build) |
| `LAMBO_DATA` | Override the data directory (device build only, `TARGET_MIYOO`) |
| `LAMBO_SAVE_DIR` | Override the save directory |
| `LAMBO_NOPACE=1` | Run without frame pacing, as fast as the host allows |
| `LAMBO_EXIT_AT=<vi>` | Stop after that many video interrupts |
| `LAMBO_PADSCRIPT=<spec>` | Press buttons at given interrupt counts (for example `560:s,570:`) |
| `LAMBO_DUMP=<dir>` | Write rendered frames as PPM images |
| `LAMBO_DUMP_FROM=<n>`, `LAMBO_DUMP_EVERY=<n>`, `LAMBO_DUMP_AT=<n>` | Limit which frames `LAMBO_DUMP` writes |
| `LAMBO_INTRES=<pct>` | Render 3D at a percentage of native resolution |
| `LAMBO_BILINEAR` | Toggle bilinear texture sampling in the software renderer (`1` on, `0` off) |
| `LAMBO_FRAMEQ=0` | Draw each batch at once instead of queueing it for both cores (A/B test) |
| `LAMBO_TEXPAD=0` | Do not pad clamped textures to a power of two (A/B test) |
| `LAMBO_STATEHASH=<n>` | Print a hash of N64 memory and the picture every n frames |
| `LAMBO_FQREFUSE=<n>` | Keep every n-th draw out of the frame queue (test of mixed drawing paths) |
| `LAMBO_THREADS=1` | Turn off the second drawing thread. The present thread still runs |
| `LAMBO_AUDIO=0` | Disable audio output |
| `LAMBO_PANEL=0` | Show each picture as soon as it is drawn. By default it waits for its own refresh of the screen, which keeps the steps even |
| `LAMBO_QROW=0`, `LAMBO_QROW8=0`, `LAMBO_ROWFAST=0`, `LAMBO_ROWNP2=0`, `LAMBO_ROWQ=0`, `LAMBO_ROWE=0`, `LAMBO_ROWZ=0`, `LAMBO_ROW2D=0`, `LAMBO_QUADSPAN=0`, `LAMBO_WHITESPAN=0`, `LAMBO_CMBNOZ=0`, `LAMBO_BLENDBIL=0`, `LAMBO_2DBILNEON=0` | Turn off one kind of fast row or span (A/B test) |
| `LAMBO_BLEND2=0` | Blend once where the game asks for two blends (A/B test) |
| `LAMBO_2DFADE=0` | Turn off miyoo64 1.7.0's handling of faded 2D pictures (A/B test) |
| `LAMBO_ENVFAST=0` | Mix held notes with the general loop (A/B test) |
| `LAMBO_LOADPIC=0` | Show the boot frames before a resumed save state |
| `LAMBO_ALPHACUT=0` | Ignore the game's own alpha-compare threshold (A/B test) |
| `LAMBO_ODDSWAP=0` | Disable odd-row TMEM swap on `LoadBlock` textures (A/B test) |
| `LAMBO_DECALBIAS=<n>` | Override the decal depth window (default `4`) |
| `LAMBO_FRAMELOG`, `LAMBO_LOGVERBOSE` | Log per-frame and verbose runtime details |
| `LAMBO_TEXDUMP=<dir>` | Write each uploaded texture as a PPM and alpha PGM into `<dir>` (the directory must already exist) |

## What has been checked

Checked on 2026-12-27 on a Miyoo Mini running Onion, with the miyoo64 1.7.0
runtime. The game's log covers 6.5 minutes of menus and racing:

| | Runtime before 1.7.0 | Runtime 1.7.0 |
| --- | --- | --- |
| Frames per second | 29.8 | 29.9 |
| Drawing time per frame, under 500 triangles | 17.1 ms | 11.4 ms |
| Drawing time per frame, 500 to 1000 triangles | 16.2 ms | 12.9 ms |
| Audio underruns | 0 | 0 |

The two sessions did not play the same scenes, so the times are approximate.
With 1.7.0, 99.7% of frames stayed up for exactly two screen refreshes. The
player reported no faults.

Save states were written in that session. An earlier build also loaded one on
the device. For 1.7.0, loading was checked with the same ARM program under
`qemu-arm`: both states from the device opened, and 149 frames after a load in
a race matched the frames after the save in picture and memory.

A save state only loads in the build that wrote it. A new release refuses
states from an older one. The Controller Pak file is separate and is kept.

Checked on 2026-12-19 on a Miyoo Mini running Onion 4.4.0, with a build made
before the fixes listed below:

- The game started from Apps, showed the menus, and ran and paused an arcade
  race.
- The race was too dark, some menu frames were drawn wrongly, and road
  markings were repeated across the road.

Those three faults reproduced in the PC build and are fixed there. Later
device runs confirmed the fixes:

- The game turns on the N64's video gamma correction. Frames are now gamma
  corrected when shown (`miyoo/hh/gfx/vi_gamma.h`).
- Menu frames are four small textures, each with its own 16-colour palette,
  loaded side by side. The renderer kept only the last palette. It now keeps
  one per palette slot (`miyoo/hh/gfx/tlut_slots.h`).
- The same textures are clamped and stretched far past the tile, with a
  repeat period shorter than the tile. They are now imported whole with the
  period repeated inside (`miyoo/hh/gfx/tile_fold.h`).
- Track textures are loaded in one block without a row step, so the N64 reads
  odd rows with their two halves swapped. The importer now does the same.

`python -m unittest tests.test_miyoo_renderer` checks the gamma curve, the
palette slots, the texture fold and the odd-row swap.
`python -m unittest tests.test_opt_miyoo_recomp tests.test_miyoo_mips64`
checks the register pass and the 64-bit functions.
`python -m unittest tests.test_miyoo_joybus` checks the controller and
Controller Pak answers, including malformed requests. The race and menu
frames were compared by eye with `docs/images/releases/v0.9.0/race-stock.png`.

Checked on 2026-12-19, on a PC only:

- `python -m unittest tests.test_gen_miyoo_recomp` checks which functions the
  generator keeps, renames, traps and hooks.
- The 32-bit PC build ran a scripted session: trademark screen, title, menus,
  name entry, then an arcade race with acceleration and steering through the
  first lap marker. Frames were inspected by eye.
- The ARM build ran 600 video interrupts under `qemu-arm` and wrote frames and
  a Controller Pak file. This run predates the race-load hook, the 32-bit
  frame buffer support and the three drawing fixes.
- The release gates in `build_miyoo.sh` passed.

The first device run's log showed 30 frames per second in a race, about 20 ms
of drawing per frame, and no audio underruns.

Not checked: Controller Pak contents after a real save, every track and mode,
other Miyoo models, and systems other than Onion.

## Known limits

- One player. Ports 2 to 4 report no controller.
- No Rumble Pak. Port 1 always holds a Controller Pak.
- The N64 expansion memory size is reported as 8 MB. **Unverified** against
  what the desktop runtime reports.
