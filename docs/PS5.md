# PS5

Status: in development. **There is no game for the PS5 yet.** The build makes a
small console test that checks the screen, sound and controllers.

The screen part has run on a PS5. Sound and controllers have only been tested on
a PC, so on a console they are **unverified**.

The plan is a homebrew title for consoles that can already run homebrew. It
draws with Mesa's RADV Vulkan driver, which is linked into the program because
the console has no Vulkan of its own.

## Which firmware works

The port sets no firmware limit of its own. Your console needs a homebrew
enabler that supports its firmware. The driver project also has to work there.
Only list a result here after someone has run the test.

| Firmware | Screen | Sound | Controllers |
| --- | --- | --- | --- |
| 14.00 | Works | Not tested | Not tested |

## Run the console test

1. Start your homebrew enabler, with its FTP server and
   [ShadowMountPlus](https://github.com/drakmor/ShadowMountPlus) or another
   loader that starts titles from `/data/homebrew`.
2. Copy the folder `PPSA99641` to `/data/homebrew/` on the console. Replace the
   old one if you have it.
3. Start **Lamborghini Console Test** from the home screen.

| Part | What to expect |
| --- | --- |
| Screen | Four upright bands: red, green, blue and white from the left. A thin yellow line around the edge. A black bar that moves to the right. |
| Sound | A low note from the left for one second, then a higher note from the right, repeated. |
| Controller | A pink square follows the left stick and grows with R2. Cross gives a strong rumble, circle a light one. |

Press OPTIONS to end the test. It also ends after 60 seconds.

The file `/data/homebrew/PPSA99641/console-test.txt` lists every button you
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
python scripts/build_ps5.py
~~~

The result is `dist/PPSA99641/`. The first run also builds the driver and takes
several minutes. Everything it downloads is pinned and stays in `build-ps5/`.

The SDK and the driver build come from
[PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan) and its two sister
repositories. They are GPL-3.0, like this project.

## How it fits together

- Patches 0082 to 0087 hold the dependency changes; see
  [patches/README.md](../patches/README.md).
- `ps5/platform.cpp` starts and ends a program the way the console expects.
- `ps5/console_test.cpp` uses the SDL drivers, Plume layer and Vulkan driver that
  the game will use, but not RT64.
- The build stops if the program needs a function that no console module
  provides. Such a call would jump to address zero.

## What is missing

- Motion sensors, for gyro steering.
- Folders for the ROM, saves and settings.
- Linking the game itself.
- Mods with their own code. The console does not allow memory to be made
  executable in the usual way.
