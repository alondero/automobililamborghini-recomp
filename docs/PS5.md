# PS5

Status: in development. **There is no game for the PS5 yet.** The build makes a
small graphics test. It has been linked and packaged, but it is **unverified**
on a console.

The plan is a homebrew title for consoles that can already run homebrew. It
draws with Mesa's RADV Vulkan driver, which is linked into the program because
the console has no Vulkan of its own.

## Which firmware works

The port sets no firmware limit of its own. Your console needs a homebrew
enabler that supports its firmware. The driver project also has to work there.
Only list a firmware here after someone has run the test on it.

| Firmware | Graphics test |
| --- | --- |
| None yet | |

## Run the graphics test

1. Start your homebrew enabler, with its FTP server and
   [ShadowMountPlus](https://github.com/drakmor/ShadowMountPlus) or another
   loader that starts titles from `/data/homebrew`.
2. Copy the folder `PPSA99641` to `/data/homebrew/` on the console.
3. Start **Lamborghini Graphics Test** from the home screen.

You should see four upright bands: red, green, blue and white from the left. A
thin yellow line runs around the edge of the screen. A black bar moves to the
right. The test closes itself after 20 seconds.

If anything differs, copy `/data/homebrew/PPSA99641/graphics-test.txt` from the
console. It says which step failed. If there is no such file, the test either
did not start or could not write to its folder. In that case, its messages are
in the console's log.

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

- Patches 0082 to 0086 hold the dependency changes; see
  [patches/README.md](../patches/README.md).
- `ps5/platform.cpp` starts and ends a program the way the console expects.
- `ps5/graphics_test.cpp` draws through the game's own SDL driver, Plume layer
  and Vulkan driver, but not through RT64.
- The build stops if the program needs a function that no console module
  provides. Such a call would jump to address zero.

## What is missing

- Sound and controller drivers for SDL.
- Folders for the ROM, saves and settings.
- Linking the game itself.
- Mods with their own code. The console does not allow memory to be made
  executable in the usual way.
