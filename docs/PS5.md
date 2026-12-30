# PS5

Status: experimental. The game runs and plays on a PS5. It has been tried on
one console so far.

This is a homebrew title for consoles that can already run homebrew. It
draws with Mesa's RADV Vulkan driver, which is linked into the program because
the console has no Vulkan of its own.

## Which firmware works

The port sets no firmware limit of its own. Your console needs a homebrew
enabler that supports its firmware. The driver project also has to work there.
Only list a result here after someone has run it.

| Firmware | Screen | Sound | Controllers | Game |
| --- | --- | --- | --- | --- |
| 14.00 | Works | Works | Works, rumble not confirmed | Works |

The first three columns are the console test. All results are as the tester
reported them.

## Play the game

You need your own USA ROM. The title does not contain one.

1. Start your homebrew enabler, with its FTP server and
   [ShadowMountPlus](https://github.com/drakmor/ShadowMountPlus) or another
   loader that starts titles from `/data/homebrew`.
2. Copy the folder `PPSA91300` to `/data/homebrew/` on the console.
3. Name your ROM `Automobili Lamborghini (USA).z64` and copy it into
   `/data/homebrew/PPSA91300/`.
4. Start **Automobili Lamborghini: Recompiled** from the home screen.

If the ROM is missing or is the wrong one, the console shows a message and the
game closes.

Cross accelerates, and the touch pad button opens the port's menu. You can
change the driving controls there.

To type your name, press the touch pad button and open **General**. Highlight
**Player Name** and press Cross. A keyboard appears. Square deletes a letter.
Choose **Done**, then press Triangle to save.

The release includes the HD texture pack, turned off. To use it, press the touch
pad button, open **Mods** and turn on **Automobili Lamborghini RT64 HD**. An
update keeps your choice.

Your saves and settings are in the `data` folder beside the ROM. **To update,
copy the new files over the old ones.** If you delete the folder first, you lose
your saves.

If the game does not start or stops, look at `data/console.log` and the newest
files in `data/logs` and `data/crashes`. Copy them before you start the game
again. Remove anything private before you share them.

## Run the console test

1. Start your homebrew enabler and its FTP server, as for the game.
2. Copy the folder `PPSA91301` to `/data/homebrew/` on the console. Replace the
   old one if you have it.
3. Start **Lamborghini Console Test** from the home screen.

| Part | What to expect |
| --- | --- |
| Screen | Four upright bands: red, green, blue and white from the left. A thin yellow line around the edge. A black bar that moves to the right. |
| Sound | A low note from the left for one second, then a higher note from the right, repeated. |
| Controller | A pink square follows the left stick and grows with R2. Cross gives a strong rumble, circle a light one. |

Press OPTIONS to end the test. It also ends after 60 seconds.

The file `/data/homebrew/PPSA91301/console-test.txt` lists every button you
pressed and any step that failed. If there is no such file, the test either did
not start or could not write to its folder. In that case, its messages are in
the console's log.

The console keeps the create and PS buttons for itself. The touch pad button
takes the place of Back/Select, which opens the port's menu.

## Build it

On Ubuntu 24.04:

~~~bash
sudo apt-get install clang-18 lld-18 llvm-18-dev libclang-18-dev libclang-rt-18-dev \
  libclc-18 llvm-spirv-18 libllvmspirvlib-18-dev glslang-tools spirv-tools \
  libdrm-dev ninja-build pkg-config bison flex rsync wget unzip python3-venv
python scripts/build_ps5.py                 # the game
python scripts/build_ps5.py --console-test  # the console test
~~~

To include the HD pack, download `automobili-lamborghini-rt64-hd.rtz` and its
metadata ZIP from a release into one folder and add `--hd-textures <folder>`.

The game needs your USA ROM at the repository root, as every build does. The
results are `dist/PPSA91300/` and `dist/PPSA91301/`. The first run also builds the
driver and takes several minutes. Everything it downloads is pinned and stays in `build-ps5/`.

The SDK and the driver build come from
[PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan) and its two sister
repositories. They are GPL-3.0, like this project.

## How it fits together

- Patches 0085 to 0093 hold the dependency changes; see
  [patches/README.md](../patches/README.md).
- CMake cross-compiles the game into static libraries with
  `cmake/ps5/toolchain.cmake` and `cmake/Ps5.cmake`. `scripts/build_ps5.py` links
  them with SDL and the driver, then converts, signs and packages the result.
- `ps5/platform.cpp` starts and ends a program the way the console expects, and
  supplies a few functions the console gives no title.
- `ps5/console_test.cpp` uses the game's SDL drivers, Plume layer and Vulkan
  driver, but not RT64.
- The driver SDK's heap serves `malloc` from direct memory, and patch 0091 puts
  guest memory there too. The console's own heap and anonymous mappings are too
  small.
- The build stops if the program needs a function that no console module
  provides. Such a call would jump to address zero.

## What is missing

- Mods. The console does not allow memory to be made executable in the usual
  way, and mods need that.
- Motion sensors, for gyro steering.
- RetroAchievements have not been tried.
