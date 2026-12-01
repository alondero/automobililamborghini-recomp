# Automobili Lamborghini: Recompiled

![Automobili Lamborghini: Recompiled fan art by Gary (POOTERMAN)](docs/lambo-fan-art.png)

Automobili Lamborghini: Recompiled is a native port of the North American
Nintendo 64 racing game for Windows and Linux, with experimental 64-bit ARM
Android builds. Static recompilation translates the original game code into a
native program. You need your own legally dumped USA cartridge copy (ROM). No
game data is included.

The port keeps the original cars, circuits and rules, then adds widescreen and
high-resolution rendering, smoother presentation, larger race fields, modern
input options, synthesized engine audio, mods and extra courses. It is pre-1.0
and under active development.

### [Download the latest release](https://github.com/alondero/automobililamborghini-recomp/releases/latest)

[Android guide](docs/ANDROID.md) · [Build from source](BUILDING.md) ·
[Player documentation](docs/README.md)

**Contents:** [What the port adds](#what-the-port-adds) ·
[Screenshots](#screenshots) · [Play the release](#play-the-release) ·
[Controls](#controls) · [Engine audio](#engine-audio) · [Settings](#settings) ·
[Saves and configuration](#saves-and-configuration) ·
[Mods and extra content](#mods-texture-packs-and-track-changes) ·
[Known limits](#known-limits)

## What the port adds

- **Modern graphics.** Widescreen expands the view instead of stretching it.
  Rendering follows the window resolution, with anti-aliasing and optional
  supersampling. Presentation can match the display refresh rate while car and
  camera motion is interpolated between game updates. Fog, draw distance and
  chase-camera framing are adjustable.
- **Bigger race fields.** Choose 2-16 total cars in single-player races.
  Fields above six can use every car type and extra colours. Fields above eight
  use two-column results and championship standings. Time trials,
  demonstrations and multiplayer keep their original counts.
- **Driving input and assists.** Rebind keyboard and controller input, use
  pedal bindings, adjust the steering dead zone and response, and tune pre-race
  menu stick sensitivity. You still drive into the pits; optional automatic
  pit-stops then operate the fuel and tyre controls. Android adds touch
  controls, optional gyro steering and auto-accelerate.
- **Engine audio.** Each car uses a synthesized engine model based on its
  V12, V10, flat-six or flat-twelve layout. The sound follows the revs,
  accelerator, gear changes and stereo position. Turbocharged cars vent boost.
  The original engine loops remain available as a launch-time option.
- **Mods, texture packs and extra courses.** The Mods tab installs texture
  packs and code mods. An optional
  [high-definition texture pack](https://github.com/alondero/automobili-lamborghini-textures/releases/latest)
  remasters cars, scenery, skies, signage and interface art. The built-in
  World Driver Championship importer uses your own North American World Driver
  Championship cartridge to prepare 58 experimental layout and direction
  variants for Time Trials and Single Race.
- **Weather and experimental graphics.** The optional Japanese weather package
  adds wet races with Retro or Modern rain on desktop. The Debug tab also has
  pre-alpha Direct3D 12 ray-traced sunlight shadows.
- **Race information and cheats.** Optional car-select cards show each car's
  name, power, top speed and acceleration. Session-only cheats can reach
  locked vehicles, enable reverse tracks, stop the race countdown, or freeze
  lap timers.
- **Save and setup options.** Import several Controller Pak formats, use
  portable mode, add custom controller mappings, and control startup with
  command-line options.

## Screenshots

| 16-car field with the original textures | 16-car field with the optional high-definition texture pack |
| --- | --- |
| ![A 16-car field with the original textures](docs/images/releases/v0.10.0/race-16-cars.png) | ![A 16-car field with the optional high-definition texture pack](docs/images/releases/v0.10.0/race-16-cars-hd.png) |

## Play the release

Release packages are available for Windows x64 and Linux x64:

1. Download the latest package from the
   [Releases page](https://github.com/alondero/automobililamborghini-recomp/releases/latest).
2. Extract it to a folder you control.
3. Add your own legal copy of the North American USA cartridge dump. The
   simplest path is to name it Automobili Lamborghini (USA).z64 or
   Automobili Lamborghini (USA).n64 and place it beside the game executable.
4. On Windows, start `lamborghini_modern.exe`. On Linux, start
   `./lamborghini_modern`. To add Automobili Lamborghini to the Linux
   applications menu with its icon (including native Wayland taskbars), run
   `./install_linux_launcher.sh` once and start it from the menu. If you move
   the extracted folder, run the installer again to refresh the launcher.

The project does not include the game data. Only the USA release is supported.
If the game cannot find the ROM, check its name and location first.
The game looks for the default filenames in the working directory, then beside
the executable. Within either folder, the .z64 file takes priority. To start
fullscreen with a ROM from another folder, run this command from the extracted
folder (use `./lamborghini_modern` on Linux).

```powershell
.\lamborghini_modern.exe --rom "../My ROMs/Automobili Lamborghini (USA).z64" --fullscreen --play
```

Use `--help` or see the [launch options](docs/configuration.md#command-line-options)
for other flags. The positional ROM path still works. The game detects byte
order from the file contents and leaves the original ROM untouched.

Android 64-bit ARM packages are also published as experimental builds, with a
file picker for importing the ROM. Android 9 or later is required. Device and
driver compatibility varies. See the [Android guide](docs/ANDROID.md).

## Controls

Use a controller if possible. The game opens its settings with Esc, F1, or the
controller menu button. Open Controls to see or change the current keyboard and
controller bindings.

Player one uses the preferred connected controller, then falls back to the
keyboard. Players two through four must be assigned in Controls. Bindings are
saved per controller profile.

The settings screen uses its own controller bindings: A accepts and Back backs
out. Pressing Back on a confirmation, such as the quit confirmation, cancels it
and returns to the settings. Quit still needs its own confirmation.

Driving holds the pedal bindings and offers optional Android gyro steering and
auto-accelerate for player one. The assists default to off and activate only
during races. See [controller help](docs/controllers.md) for setup and tuning.

The Enhancements settings tab also offers an optional menu stick sensitivity so
a shorter stick deflection moves between pre-race menu options. It defaults to
off and does not affect race steering.

**Show car details on car select** adds each car's name, power, top speed and
acceleration to the car select screen. It is off by default. See
[car select info](docs/car-select-info.md).

## Engine audio

Engine sounds are synthesized for each car's engine layout: V12, V10,
flat-six or flat-twelve. They follow the revs, accelerator, gear changes and
stereo position. Lifting off sounds different from accelerating, and the
turbocharged cars vent boost. Set `LAMBO_ENGINE_AUDIO=0` before
launching to use the original sounds. See [engine audio](docs/engine-audio.md)
for comparisons, implementation details and tuning.

## Settings

The settings screen includes:

- graphics and window options;
- widescreen, frame presentation, fog, camera, and draw-distance options;
- controller profiles and player assignment (Controls);
- pedal bindings and driving assists (Driving);
- player name;
- code mod and texture-pack management (Mods).

Tabs are ordered General, Graphics, Enhancements, Controls, Driving, Cheats,
Mods, Debug.

Some changes apply immediately. Graphics backend, window size, and texture
packs need a restart. The screen shows when Apply or Discard is required.

## Saves and configuration

On Windows, files are stored in:

~~~text
%LOCALAPPDATA%/LamborghiniRecomp
~~~

On Linux, files are stored in:

~~~text
$XDG_CONFIG_HOME/LamborghiniRecomp
or ~/.config/LamborghiniRecomp
~~~

The folder contains settings, controller profiles, driver information, and the
Controller Pak save. Windows logs use the same application folder. Linux logs
use `$XDG_STATE_HOME/LamborghiniRecomp` or
`~/.local/state/LamborghiniRecomp`. To keep files beside the executable, use
portable mode with the portable flag, the LAMBO_PORTABLE environment variable,
or an empty portable.txt file.

Android keeps these files in the app's private storage. Clearing app data or
uninstalling the app removes them, so export saves before doing that.

The game uses a Controller Pak for records and progress. The port can import
raw MPK/PAK files, four-controller MPK files, Mupen64Plus-Next SRM files, and
DexDrive N64 files. Drag a save onto the executable or use the import-save
option. The source file is not changed.

## Mods, texture packs and track changes

On desktop, open **Settings > Mods** during play and find **World Driver
Championship tracks**. On Android, find it in the launcher. You’ll need your
own North American World Driver Championship ROM to prepare 58 extra courses
for Time Trials and Single Race. These races share Circuit 1’s record slot.
See the [course setup guide](docs/wdc-tracks.md).

The launcher and Settings include a Mods tab for code mods and texture packs.
Install, enable, disable, and order texture packs there; Settings > Graphics no
longer has a separate texture-pack path.
Code packages must target Lamborghini Recompiled. See [Modding](docs/modding.md).
Ordinary `.rtz` packs use their filename stem as their mod identity and have no
minimum-version gate; keep filenames stable and check artwork compatibility.
Texture packs are optional; the game does not require replacement artwork.
The [texture-pack project](https://github.com/alondero/automobili-lamborghini-textures/releases/latest)
publishes a full high-definition pack and smaller text and heads-up display
(HUD) packs.
Choose one overlapping pack at a time; each metadata archive contains its
credits and licences. See [Texture packs](docs/TEXTURES.md).

### Optional weather and rain

The experimental **JP weather** package is available as
`lambo_jp_weather.nrm` alongside the release downloads. On desktop:

1. If the launcher is hidden, enable **Settings > General > Show launcher at
   startup**, Apply, then restart the game.
2. In the launcher, open **Mods**, choose **Install Mods**, and select the `.nrm`
   file. Install code mods before choosing Play.
3. Enable **JP weather (experimental)**. Open its settings, choose **Weather:
   Wet**, then **Rain style: Retro** or
   **Modern**. Set rain intensity and camera droplets as desired.
4. Close Mods, choose Play, and start a new race. Championship uses its
   individual round weather settings. Later code-mod changes require a restart.

Retro draws chunky pixel rain. Modern adds thin, speed-aware streaks, rounded
lens droplets and rippling puddles. Both use storm clouds and wet-road effects.
Rain does not require ray-tracing hardware or a texture pack.

The package requires v0.11.0 or newer. Windows rain was tested with Direct3D
12; Linux visual rain remains unverified. **Do not enable this code mod on
Android:** the tested SM-T720 build crashes during startup with it enabled.
Texture packs and dry races were tested separately. See
[rain rendering](docs/rain.md) and [mod installation](docs/modding.md).

Track Lab can apply experimental visibility corrections to stock tracks. It
does not support general custom tracks, collision, navigation, or AI. See
[Modding](docs/modding.md) and [Track Lab](docs/TRACK_LAB.md).

## Known limits

- Only the North American USA release is supported.
- Windows x64 and Linux x64 are the documented desktop release targets.
- Android is experimental with device-specific driver limits. The optional
  JP weather code mod crashes at startup on the tested SM-T720.
- No current macOS release or end-to-end support claim is documented.
- Mod support is experimental; port-patched functions have hook restrictions.
- The port is pre-1.0 and under active development. A problem may depend on
  the graphics driver, controller, save format, or platform.

For developer information, start at the
[documentation map](docs/README.md). The short build path is in
[BUILDING.md](BUILDING.md).

## Special thanks

Thanks to [Gary (POOTERMAN)](https://www.deviantart.com/pooterman) for creating
and sharing the fan art featured at the top of this README and used for the
Windows, Linux, and Android application icons.

## Legal

This repository does not contain the original game ROM or its assets. Code
original to this repository is released under the
[GNU General Public License v3.0](LICENSE). The dependency submodules and
their local patches keep their own licenses.
