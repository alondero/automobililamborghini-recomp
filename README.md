# Automobili Lamborghini: Recompiled

![Automobili Lamborghini: Recompiled fan art by Gary (POOTERMAN)](docs/lambo-fan-art.png)

Automobili Lamborghini: Recompiled is a native port of the North American
Nintendo 64 racing game for Windows and Linux, with experimental 64-bit ARM
Android builds, experimental Miyoo Mini handheld packages and an experimental
PS5 homebrew package. Static
recompilation translates the original game code into a native program. You
need your own legally dumped USA cartridge copy (ROM). No game data is
included.

The port keeps the original cars, circuits and rules, then adds widescreen and
high-resolution rendering, smoother presentation, larger race fields, modern
input options, synthesized engine audio, mods and extra courses.

### [Download the latest release](https://github.com/alondero/automobililamborghini-recomp/releases/latest)

[Android guide](docs/ANDROID.md) · [Build from source](BUILDING.md) ·
[Player documentation](docs/README.md)

## Supported game copy

| Game edition | Size | CRC32 | SHA-256 | Accepted files |
| --- | ---: | --- | --- | --- |
| Automobili Lamborghini (USA), Nintendo 64 | 4194304 bytes | `a4374eac` | `cab2467684a58bc19c787423d704a961aa497629763367d9fe691172de58591c` | `.z64`, `.n64`, `.v64` |

Use an unheadered dump. The hashes are for the 4 MiB big-endian `.z64` copy.
The port detects byte order from the file contents, so a byte-swapped copy of
the same cartridge can be read but hashes differently. The Japanese cartridge
is experimental and is not supported by release builds.

**Contents:** [Supported game copy](#supported-game-copy) ·
[What the port adds](#what-the-port-adds) ·
[Screenshots](#screenshots) · [Play the release](#play-the-release) ·
[Launcher integration](#launcher-and-command-line-integration) ·
[Controls](#controls) · [Engine audio](#engine-audio) · [Settings](#settings) ·
[Saves and configuration](#saves-and-configuration) ·
[Mods and extra content](#mods-texture-packs-and-track-changes) ·
[Known limits](#known-limits)

## What the port adds

- **Modern graphics.** Widescreen expands the view instead of stretching it.
  Rendering follows the window resolution, with anti-aliasing and optional
  supersampling. Presentation can match the display refresh rate while car and
  camera motion is interpolated between game updates. Fog, draw distance and
  chase-camera framing are adjustable. Optional camera reactions, hood and
  bumper views, glow, colour grading, speed blur, darker corners, sky and sun
  reflections on car paint, exhaust flames, wall sparks, soft smoke and lasting
  tire marks can be turned on separately or with the Authentic 1997, Low
  hardware, Modern 2026 and Ultra presets; a performance display and dynamic
  resolution are also available. See
  [presets and performance](docs/presets-and-performance.md).
- **Bigger race fields.** Choose 2-16 total cars in single-player races.
  Fields above six can use every car type and extra colours. Fields above eight
  use two-column results and championship standings. Time trials,
  demonstrations and multiplayer keep their original counts.
- **Driving input and assists.** Rebind keyboard and controller input, use
  pedal bindings, adjust the steering dead zone and response, and tune pre-race
  menu stick sensitivity. You still drive into the pits; optional automatic
  pit-stops then operate the fuel and tyre controls. An optional display shows
  how worn each tyre is. Optional [force feedback](docs/force-feedback.md) drives
  steering wheels and controller triggers; it has not been tried on real
  devices. Android adds touch
  controls, touch menus, optional gyro steering and auto-accelerate.
- **Engine audio.** Each car uses a synthesized engine model based on its
  V12, V10, flat-six or flat-twelve layout. The sound follows the revs,
  accelerator, gear changes and stereo position. Turbocharged cars vent boost.
  The original engine loops remain available as a launch-time option.
- **Mods, texture packs and extra courses.** The Mods tab installs texture
  packs and code mods. On Windows and Linux it can also download the optional
  [high-definition texture pack](https://github.com/alondero/automobili-lamborghini-textures/releases/latest),
  which remasters cars, scenery, skies, signage and interface art. The built-in
  World Driver Championship importer uses your own North American World Driver
  Championship cartridge to prepare 58 experimental layout and direction
  variants for Time Trials and Single Race.
- **Weather and time of day.** Race at sunset, at night with headlights, in the
  rain, or from day into night. Each championship round can have its own
  weather. See [weather](docs/weather.md).
- **Modern race display.** A sharp new display with running order, lap
  differences, a map and a radar. The original one stays the default. See
  [race display](docs/modern-hud.md).
- **Rear-view mirror.** An optional mirror shows the cars behind you in the cockpit,
  hood and bumper views. See [rear-view mirror](docs/rear-view-mirror.md).
- **Fair rivals.** Choose computer drivers that keep their own pace and never wait for
  you, or ones that race you closely. Set their skill, add a slipstream and mix the
  starting grid. See [computer drivers](docs/rivals.md).
- **Mirrored courses and your own championships.** Race any course mirrored or in reverse,
  with records for each. Build a championship of 3 to 12 rounds. See
  [race modes](docs/race-modes.md).
- **Paint shop.** Give each car your own colour, a metallic, pearl or matte finish and
  other wheels. See [paint shop](docs/paint-shop.md).
- **Ghosts, replay and photo mode.** Race a see-through car that drives your best lap or a
  friend's. Watch the race again with trackside cameras, and take pictures. See
  [ghosts and replay](docs/ghosts-and-replay.md).
- **Showroom and quick restart.** Turn the camera round the car you are
  choosing and rev its engine. Restart any race from the pause menu. See
  [showroom](docs/showroom.md) and [quick restart](docs/quick-restart.md).
- **Quick race.** One page in the launcher sets up circuit, weather, cars and
  laps, and starts the race. See [quick race](docs/quick-race.md).
- **Your own music, and sounds of the road.** Put songs in a folder and they
  replace the game's. Tyres, wind, tunnel echo and exhaust pops are optional.
  See [music](docs/music.md) and [sounds](docs/environment-audio.md).
- **Experimental graphics.** The Debug tab has
  pre-alpha Direct3D 12 ray-traced sunlight shadows. Graphics has an
  experimental [HDR output](docs/hdr.md) option for HDR screens.
- **Race information and cheats.** Optional car-select cards show each car's
  name, power, top speed and acceleration. Session-only cheats can reach
  locked vehicles, stop the race countdown, or freeze lap timers.
- **RetroAchievements.** Sign in on the Achievements tab to earn achievements in
  casual mode. Tested only on Linux with a test server; Windows and the live
  service are unverified. See the [RetroAchievements guide](docs/achievements.md).
- **Save and setup options.** Import several Controller Pak formats, use
  portable mode, add custom controller mappings, and control startup with
  command-line options.

### Feature and status summary

- Frame rate: original rate, or display-rate presentation with interpolation
  (for example, 60 FPS on a 60 Hz display).
- Widescreen: yes, with an expanded view and adjustable HUD width.
- Race display: the original one, or a new one drawn at full resolution.
- HD textures: yes, through the optional high-definition texture pack.
- Mods: experimental code mods and texture packs.
- Local multiplayer: yes, up to four players.
- Online play: no.
- Steam Deck: unverified on a real one. The first start picks settings for it;
  see [Steam Deck](docs/steam-deck.md).
- Completeness: 1.0 release.
- AI-assisted: yes. AI tools help draft code and analysis; the source, tests,
  and reviewed pull requests are the project record.

## Screenshots

| 16-car field with the original textures | 16-car field with the optional high-definition texture pack |
| --- | --- |
| ![A 16-car field with the original textures](docs/images/releases/v0.10.0/race-16-cars.png) | ![A 16-car field with the optional high-definition texture pack](docs/images/releases/v0.10.0/race-16-cars-hd.png) |

## Play the release

Release packages are available for Windows x64 and Linux x64:

1. Download the latest package from the
   [Releases page](https://github.com/alondero/automobililamborghini-recomp/releases/latest).
2. Extract it to a folder you control.
3. Have your own legal copy of the North American USA cartridge dump ready.
4. On Windows, start `lamborghini_modern.exe`. On Linux, start
   `./lamborghini_modern`. To add Automobili Lamborghini to the Linux
   applications menu with its icon (including native Wayland taskbars), run
   `./install_linux_launcher.sh` once and start it from the menu. If you move
   the extracted folder, run the installer again to refresh the launcher.
5. If prompted, choose **Browse…** and select your Nintendo 64 ROM. The game
   saves a verified copy in its data folder for future launches.

The project does not include the game data. Only the USA release is supported.
The game automatically finds `Automobili Lamborghini (USA).z64` or
`Automobili Lamborghini (USA).n64` in the working directory, then beside the
executable. Within either folder, the .z64 file takes priority. To start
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

Experimental Miyoo Mini packages are also published with each release. The
package holds the handheld build only and still needs your own USA ROM on the
SD card. See the [Miyoo Mini guide](docs/MIYOO.md) for installation, controls,
and what has been checked on a device.

Experimental PS5 homebrew packages are also published with each release. They
need a console that can already run homebrew and your own USA ROM. See the
[PS5 guide](docs/PS5.md) for installation, controls, and what has been checked
on a console.

## Launcher and command-line integration

Desktop releases include `recomplauncher.json` beside the executable. The
executable is `lamborghini_modern.exe` on Windows and `./lamborghini_modern`
on Linux. A launcher can start the game without opening the first-run ROM
picker:

```powershell
.\lamborghini_modern.exe --game "..\ROMs\Automobili Lamborghini (USA).z64" --data "..\LamborghiniData" --play --no-update-check
```

Use `./lamborghini_modern` and a Linux path on Linux. The integration options
are:

| Option or variable | Effect |
| --- | --- |
| `--game PATH` / `--rom PATH` | Load the specified USA copy and skip the ROM picker. A positional path also works. |
| `--data PATH` / `--data-dir PATH` | Keep settings, saves, mods, logs, crash reports, and the default save-state file in one folder. |
| `RECOMPLAUNCHER_DATA` | Select the same data folder when no `--data` or `--data-dir` argument is present. |
| `--play` | Start the game instead of showing the built-in launcher. |
| `--no-update-check` | Accepted for launcher compatibility. This port does not run a self-update check. |
| `--portable` / `LAMBO_PORTABLE=1` / `portable.txt` | Keep the same files beside the executable instead of the platform profile. An empty `portable.txt` beside the executable is enough. |

The default data folder is `%LOCALAPPDATA%/LamborghiniRecomp` on Windows and
`$XDG_CONFIG_HOME/LamborghiniRecomp` or `~/.config/LamborghiniRecomp` on Linux.
macOS has no supported release; unsupported Unix-like builds use the same XDG
fallback. Linux logs use `$XDG_STATE_HOME/LamborghiniRecomp` or
`~/.local/state/LamborghiniRecomp` unless a data folder or portable mode is
selected. Settings are human-readable JSON files. Release archives do not
include a populated settings file; the game creates defaults on first run.

## Controls

Use a controller if possible. The game opens its settings with F1 or the Toggle
Menu binding. The main settings are also in the game's own menu: choose OPTIONS
on the START screen. Toggle Menu defaults to Esc on keyboard and the controller menu
button. Open Controls to see or change the current keyboard and controller
bindings.

In a race, the right stick turns the camera and Select changes the view, from in
car to wide (V on a keyboard). Pause first to open settings with Select. See
[camera controls](docs/controllers.md#camera).

Player one uses the preferred connected controller, then falls back to the
keyboard. Players two through four must be assigned in Controls. Bindings are
saved per controller profile.

The settings screen uses its own menu bindings. Keyboard defaults are Return to
accept, F2 to go back, F to apply, and F3/F4 to switch tabs. Controller defaults
are South to accept, West to go back, and the shoulder buttons to switch tabs.
Pressing Back on a confirmation, such as the quit confirmation, cancels it and
returns to the settings. Quit still needs its own confirmation.

Driving holds the pedal bindings and offers optional Android gyro steering and
auto-accelerate for player one. The assists default to off and activate only
during races. See [controller help](docs/controllers.md) for setup and tuning.

The advanced settings in General also offer an optional menu stick sensitivity so
a shorter stick deflection moves between pre-race menu options. It defaults to
off and does not affect race steering.

**Skip copyright screen** in General is off by default. Turn it on to go
straight to the PRESS START screen when the game starts.

**Car details on car select** adds each car's name, power, top speed and
acceleration to the car select screen. It is off by default. See
[car select info](docs/car-select-info.md).

## Engine audio

Engine sounds are synthesized for each car's engine layout: V12, V10,
flat-six or flat-twelve. They follow the revs, accelerator, gear changes and
stereo position. Lifting off sounds different from accelerating, and the
turbocharged cars vent boost. Set Engine sound to
Original in Enhancements to use the original sounds. See [engine audio](docs/engine-audio.md)
for comparisons, implementation details and tuning.

## Settings

The settings screen includes:

- graphics and window options;
- widescreen, frame presentation, fog, camera, and draw-distance options;
- controller profiles and player assignment (Controls);
- pedal bindings and driving assists (Driving);
- player name;
- RetroAchievements sign-in and list (Achievements);
- code mod and texture-pack management (Mods).

Tabs are ordered General, Graphics, Enhancements, Controls, Driving, Cheats,
Mods, Debug.

Each tab groups related options. Less common ones sit behind a button such as
**Show advanced settings**. Select an option to read what it does.

General, Graphics and Driving changes take effect when you choose Apply. The
other tabs save changes straight away. A change of graphics API needs a restart.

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

The game uses a Controller Pak for records and progress. Each controller port
writes its own MPK file, so multiplayer ghost saves do not overwrite one
another; a legacy port-one MPK is still read as a fallback. Records load and
save automatically without the original Controller Pak and Rumble Pak prompt
screens. The port can import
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

To get the HD textures on Windows or Linux, choose **HD texture pack** in the
Mods list and press **Download**. The game puts the pack in the right folder.
You can then turn it on or off in the same list. Press **Update** later to get a
newer pack.

Code packages must target Lamborghini Recompiled. See [Modding](docs/modding.md).
Ordinary `.rtz` packs use their filename stem as their mod identity and have no
minimum-version gate; keep filenames stable and check artwork compatibility.
Texture packs are optional; the game does not require replacement artwork.
The [texture-pack project](https://github.com/alondero/automobili-lamborghini-textures/releases/latest)
publishes a full high-definition pack and smaller text and heads-up display
(HUD) packs.
Choose one overlapping pack at a time; each metadata archive contains its
credits and licences. See [Texture packs](docs/TEXTURES.md).

### Weather and rain

Choose it in F1 settings, **Enhancements**, **Weather and time of day**. No
mod is needed. See [weather](docs/weather.md).

The older **JP weather** package still works while that setting is Original. It is
available as `lambo_jp_weather.nrm` alongside the release downloads. On desktop:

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
- Miyoo Mini is experimental. It holds 30 frames per second in the sessions
  logged on one Miyoo Mini with Onion. Other models and systems are unchecked.
- PS5 is experimental homebrew and has only been tried on one console with
  firmware 14.00. Mods and motion sensors are unavailable.
- No current macOS release or end-to-end support claim is documented.
- HDR output is experimental and has not been checked on a real HDR screen.
- Car reflections mirror only the sky and the sun, not the track, other cars or
  lamps. The modern camera, effects, reflections and presets were checked on a
  software Vulkan driver only: Direct3D 12, Metal, Android, HDR screens, 2x
  MSAA, ray-traced shadows with the new effects, the preset camera in split
  screen, night and rain effects, and timings on a real graphics card are
  unchecked.
- Mod support is experimental; mods cannot hook stubbed or native functions.
- A problem may depend on the graphics driver, controller, save format, or
  platform.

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
