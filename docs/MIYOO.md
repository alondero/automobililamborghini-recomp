# Miyoo Mini

Status: experimental. An early build booted, ran its menus and drove a race on
a real Miyoo Mini (see [What has been checked](#what-has-been-checked)). That
run showed three drawing faults. They are fixed in the PC build of the same
sources. A second run confirmed two of the fixes. The menu frame fix, the
handheld menu and save states are **unverified** on hardware.

This is a separate build of the USA game for the Miyoo Mini family of
handhelds. It has no GPU, so it draws with a software renderer. It starts as
the original game. Three enhancements can be turned on in its
[options](#options): 60 FPS, a longer draw distance and more cars. It has none
of the desktop port's other enhancements: no widescreen, texture packs or mods.
It is one player only.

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
| MENU | Handheld menu: save states, controls, options, exit |

## Options

Press MENU and choose OPTIONS. LEFT and RIGHT change a setting. Settings are
kept for the next start.

| Setting | Choices | What it does |
| --- | --- | --- |
| 60 FPS | OFF, ON | Shows an extra picture between every two in a race. The race looks smoother. Its speed does not change. |
| DRAW DISTANCE | ORIGINAL, FAR, VERY FAR, UNLIMITED | Draws more of the track ahead and thins the distant fog. |
| CARS PER RACE | 2 to 16 | Sets how many cars race. The original game has 6. It starts with your next new race. |

All three make the Miyoo work harder. If the game slows down, turn one off.

- 60 FPS turns itself off where the Miyoo is too slow, and on again later.
  Menus always run at 30.
- UNLIMITED shows the whole track on the three basic circuits only. The other
  circuits keep their own limits, because the game hides parts of them on
  purpose.
- The number of cars works in Arcade and the championships. A championship
  keeps the number it started with. Time Trial keeps its own number.

These settings are new. They work in the PC build, but have **not** been tried
on a real Miyoo yet.

## Saves

The game saves to an emulated Controller Pak in port 1. The file is
`App/AutomobiliLamborghini/data/mempak.mpk`. It is written shortly after the
game changes it and again on exit. Rumble is not available.

The log of the last session is `App/AutomobiliLamborghini/data/console.log`.
Attach it to a bug report.

## How the build differs from the desktop port

| Part | Desktop | Miyoo |
| --- | --- | --- |
| Recompiler inputs | `lamborghini.us.toml` with enhancement patches | `scripts/gen_miyoo_recomp.py`: the same symbols, no patches |
| Runtime | N64ModernRuntime | `miyoo/hh`, vendored from miyoo64 |
| Renderer | RT64 on a GPU | Software renderer in `miyoo/hh/gfx` |
| Functions replaced by guest C | `guest/*.c` | The same, with the original OPTIONS screen |
| Host calls from guest C | `src/lambo_*_seams.cpp` | `miyoo/hh/hh_enhance.c` |

The guest C asks its host about every enhancement. `hh_enhance.c` gives the
answer that keeps the original behavior, except for the three options. Two of
its answers are host requirements, not enhancements. One lets the boot
thread's polling loop wait for an event, because threads here switch only
when one waits. The other holds the race load until queued menu frames have
drawn, because the load overwrites data those frames still use and a host
reads the cartridge at once.

The guest C keeps an enlarged field of car records above the 8 MB of N64
memory (see [Race fields](race-fields.md)), so the emulated memory is
0x924000 bytes long. The game is still told of 8 MB.

`miyoo/hh/hh_lambo.c` holds the game-specific bridges: the controller and
Controller Pak answers, the private video-interface state the game keeps, and
the audio player registration.

The runtime in `miyoo/` comes from
[miyoo64](https://github.com/mr-finster/miyoo64) (MIT, commit `fe82033`), from
its Dr. Mario 64 port. Its licence is `miyoo/LICENSE.miyoo64`. Changes made
here are under this repository's licence.

## Performance work

The game runs its logic 30 times a second, so one frame has 33.3 ms. Three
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
- **Gamma correction.** On a 640x480 screen the present thread corrects the
  picture while it doubles it. On a larger panel, or with `LAMBO_PRESCOPY=1`
  or `LAMBO_FILL=1`, the game thread still does it.

These are **simulated** times for a 1.2 GHz Cortex-A7, from instruction counts
under `qemu-arm` and a simple timing and cache model. They are **unverified**
on a device. The model is not in this repository.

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

By the same model, two pictures for each game step would take about 26 ms of
the 33.3 ms if both cores shared the work evenly. These numbers predate the
guest C replacements, the longer draw distance and the larger fields. The cost
of those is **not measured**.

## How the options work

`miyoo/hh/hh_options.c` lists the rows. `miyoo/hh/kit/platform/miyoo_options.c`
draws the page and writes the changed keys to `data/debug.cfg`. It keeps every
other line of that file. This is the way miyoo64's other ports do it, and the
page is their file, unchanged.

- **60 FPS** (`hh_interp.c`). The game still runs 30 steps a second and makes
  one display list for each. The renderer draws the list twice. The first
  picture uses matrices halfway from the last step's. The second is the game's
  own. The scene builder's host calls put a tag in the list before each
  object, so a matrix is only blended with the same object's last one. The
  camera moves halfway along its path. Track segments, smoke, skid marks and
  the race display are not blended on their own; they move with the camera or
  stay as they are. A jump of the camera is not blended. The present thread
  holds the second picture back until 16 ms after the first, so the game's own
  pictures appear up to 16 ms later than with the option off. Two steps in a
  row with more than 29 ms of drawing stop the first picture. Sixty steps that
  leave room for it bring it back.
- **Draw distance** (`hh_drawdist.c`) and **cars per race** (`hh_racefield.c`)
  are C versions of `src/lambo_no_lod.cpp` and `src/lambo_race_field.cpp`.
  Draw distance also moves the far plane of the lens, which lies at the first
  circuit's original radius. This renderer clips there, so a longer radius
  alone showed nothing new. The game's fog ends at the far plane and moves too.
  Simpler models for distant cars are kept, unlike on desktop.

## Build

The build needs Linux or WSL, Python 3 with numpy, `cmake`, a host compiler,
`clang` and `lld` (for the MIPS code in `guest/`; `LAMBO_GUEST_CLANG` and
`LAMBO_GUEST_LINKER` name other versions), and the Miyoo Mini cross toolchain
([shauninman/miyoomini-toolchain-buildroot](https://github.com/shauninman/miyoomini-toolchain-buildroot),
release v0.0.3) unpacked at `/opt/miyoomini-toolchain`. Set `MIYOO_TOOLCHAIN`
for another location.

~~~sh
miyoo/tools/setup.sh <build dir> <rom>
miyoo/tools/build_miyoo.sh <build dir> <output zip>
~~~

`setup.sh` builds N64Recomp at the commit in `miyoo/N64RECOMP_COMMIT`, checks
the ROM, and writes the recompiled and optimized C into the build directory.
It compiles `guest/*.c` for MIPS and recompiles that too. Most of that C is made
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
| `LAMBO_FPS60=1` | The 60 FPS option. With `LAMBO_NOPACE=1` it never turns itself off |
| `LAMBO_DRAW_DISTANCE=<n>` | The draw distance option: `1` original, up to `10` times as far, `0` unlimited |
| `LAMBO_RACE_CARS=<n>` | The cars per race option, `2` to `16` |
| `LAMBO_INTRES=<pct>` | Render 3D at a percentage of native resolution |
| `LAMBO_BILINEAR` | Toggle bilinear texture sampling in the software renderer (`1` on, `0` off) |
| `LAMBO_FRAMEQ=0` | Draw each batch at once instead of queueing it for both cores (A/B test) |
| `LAMBO_TEXPAD=0` | Do not pad clamped textures to a power of two (A/B test) |
| `LAMBO_STATEHASH=<n>` | Print a hash of N64 memory and the picture every n frames |
| `LAMBO_FQREFUSE=<n>` | Keep every n-th draw out of the frame queue (test of mixed drawing paths) |
| `LAMBO_THREADS=1` | Turn off the second drawing thread. The present thread still runs |
| `LAMBO_AUDIO=0` | Disable audio output |
| `LAMBO_ODDSWAP=0` | Disable odd-row TMEM swap on `LoadBlock` textures (A/B test) |
| `LAMBO_DECALBIAS=<n>` | Override the decal depth window (default `4`) |
| `LAMBO_FRAMELOG`, `LAMBO_LOGVERBOSE` | Log per-frame and verbose runtime details |
| `LAMBO_TEXDUMP=<dir>` | Write each uploaded texture as a PPM and alpha PGM into `<dir>` (the directory must already exist) |

## What has been checked

Checked on 2026-12-19 on a Miyoo Mini running Onion 4.4.0, with a build made
before the fixes listed below:

- The game started from Apps, showed the menus, and ran and paused an arcade
  race.
- The race was too dark, some menu frames were drawn wrongly, and road
  markings were repeated across the road.

Those three faults reproduced in the PC build and are fixed there. A second
device run confirmed the brightness and road fixes; the menu frame fix came
after it and is **unverified** on the device:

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
`python -m unittest tests.test_miyoo_enhance` gives the same random race
states to this port's and the desktop's race field and draw distance code and
compares every answer and all of N64 memory. `tests.test_miyoo_interp` checks
the blending rules, `tests.test_miyoo_seams` the host calls' answers and
`tests.test_miyoo_options` the options file.
`python -m unittest tests.test_miyoo_joybus` checks the controller and
Controller Pak answers, including malformed requests. The race and menu
frames were compared by eye with `docs/images/releases/v0.9.0/race-stock.png`.

Checked on 2026-12-19, on a PC only:

- `python -m unittest tests.test_gen_miyoo_recomp` checks which functions the
  generator keeps, renames, traps and replaces.
- The 32-bit PC build ran a scripted session: trademark screen, title, menus,
  name entry, then an arcade race with acceleration and steering through the
  first lap marker. Frames were inspected by eye.
- The ARM build ran 600 video interrupts under `qemu-arm` and wrote frames and
  a Controller Pak file. This run predates the race-load hook, the 32-bit
  frame buffer support and the three drawing fixes.
- The release gates in `build_miyoo.sh` passed.

Checked on 2026-12-23, on a PC and without a ROM:

- A made-up scene of two squares was drawn through the real renderer. With
  60 FPS on, the camera and the moving square were halfway in each extra
  picture, a jump of the camera was not blended, and the other pictures and
  the frame buffers were the same as with it off. The ARM build under
  `qemu-arm` drew the same pictures as the PC build.
- In that scene the ARM build showed a picture every 16 to 18 ms with 60 FPS
  on, and about every 33 ms with it off.
- The options page was drawn by the ARM build and inspected by eye.

Checked on 2026-12-23 with the USA ROM, on a PC, by scripted runs:

- With the options off, the PC build printed the same picture hashes as the
  build before the guest C: 88 samples of an arcade race to interrupt 3600.
- 16 cars started an arcade race in both series and a championship, and 12 a
  single race. The rank display counted them. A time trial kept one car.
- With 60 FPS on, 13 consecutive pictures at each of four points of a race
  changed in even steps. At the start line only the idling car moved.
- A longer draw distance showed more scenery and thinner fog on the first
  circuit of each series.
- `smoke_arm.sh` passed. The ARM build under `qemu-arm` matched the PC build
  with the options off, and with 60 FPS, unlimited distance and 16 cars on.

The first device run's log showed 30 frames per second in a race, about 20 ms
of drawing per frame, and no audio underruns.

Not checked: the options and their speed on a device, a full race or its
results with 16 cars, the options on the other circuits,
the menu frame fix on a device, how the sound sounds, the
handheld menu, save states, Controller Pak contents after a real save, the
other tracks and modes, and the cost of gamma correction on the device.

## Known limits

- One player. Ports 2 to 4 report no controller.
- No Rumble Pak. Port 1 always holds a Controller Pak.
- The N64 expansion memory size is reported as 8 MB. **Unverified** against
  what the desktop runtime reports.
