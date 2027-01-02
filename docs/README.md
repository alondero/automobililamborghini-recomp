# Documentation map

This project has two audiences. Players need a short path to a working game.
Developers need evidence, ownership, and exact boundaries.

## Start here

| Task | Read |
| --- | --- |
| Install a release | [README](../README.md) |
| Build from source | [BUILDING.md](../BUILDING.md) |
| Report a player problem | [Bug report template](../.github/ISSUE_TEMPLATE/bug_report.md) |
| Add a feature proposal | [Feature request template](../.github/ISSUE_TEMPLATE/feature_request.md) |
| Record a ROM finding | [Reverse-engineering template](../.github/ISSUE_TEMPLATE/reverse_engineering.md) |
| Make a code change | [CONTRIBUTING.md](../CONTRIBUTING.md) |

## Player help

- [README](../README.md) explains supported platforms, installation, controls,
  settings, saves, and known limits.
- [Configuration](configuration.md) is the current player-facing file and
  environment reference. It is mainly for troubleshooting and advanced users;
  it does not promise a stable schema for developer-only variables.
- [Force feedback](force-feedback.md) covers steering wheels and controller triggers.
- [Steam Deck](steam-deck.md) covers the first-start settings and playing without a
  keyboard.
- [Android](ANDROID.md) covers the ARM64 build and device-specific driver
  notes.
- [Miyoo Mini](MIYOO.md) covers the experimental stock-game build for the
  Miyoo Mini handhelds.
- [PS5](PS5.md) covers the experimental homebrew PS5 build and its console test.
- [Texture packs](TEXTURES.md) describes the supported texture replacement
  format.
- [World Driver Championship tracks](wdc-tracks.md) covers setup in the desktop
  Mods tab and the Android launcher.
- [RetroAchievements](achievements.md) covers sign-in, earning achievements, and what
  has been tested.
- [Post-processing](post-processing.md) covers glow, colour grading, speed blur and
  darker corners in a race.
- [Car reflections](car-reflections.md) covers which draws reflect, what they mirror
  and the limits.
- [Presets and performance](presets-and-performance.md) covers the graphics presets,
  the performance display and dynamic resolution.
- [Weather and time of day](weather.md) covers sunset, night, rain, changing races and
  championship rounds.
- [Race display](modern-hud.md) covers the new display and its choices.
- [Showroom](showroom.md) covers the car select screen with a camera you can turn.
- [Rear-view mirror](rear-view-mirror.md) covers the mirror of the in-car views, what it
  shows and its limits.
- [Computer drivers](rivals.md) covers fair and close rivals, their skill, the slipstream and the starting grid.
- [Race modes](race-modes.md) covers reverse and mirrored courses, records and championships of your own.
- [Paint shop](paint-shop.md) covers your own colours, finishes and wheels.
- [Ghosts, replay and photo mode](ghosts-and-replay.md) covers laps to race against, watching a race again and taking pictures.
- [Quick race](quick-race.md) covers the page that sets up a race in one place.
- [Quick restart](quick-restart.md) covers RESTART, RACE AGAIN and the key.
- [Your own music](music.md) covers file names, formats and loops.
- [Tyres, wind and tunnels](environment-audio.md) covers the sounds of the road and
  the volumes.
- [Modern effects](modern-effects.md) covers smoke, sparks, exhaust flames and tire
  marks.
- [HDR output](hdr.md) covers setup, limits, the presentation design and what has
  been tested.
- [Track Lab](TRACK_LAB.md) describes experimental visibility corrections and
  geometry bundles, including elevation edits and generated oval replacements.

## Developer help

- [Architecture](architecture.md) defines runtime ownership, generated code,
  threads, guest memory, patches, and the intended direction.
- [Decompilation](decompilation.md) defines the long-term source-recovery
  approach, measurement contract, and current progress map.
- [Names in guest source](guest-naming.md) says where to find a function, value or
  record in the recovered source, how to name one, and what is still unknown.
- [Testing](testing.md) lists host, ROM-backed, and end-to-end checks with
  exact commands.
- [Performance audit](performance.md) ranks lower-hardware opportunities,
  records the implemented changes, and links the remaining work.
- [Security](SECURITY.md) lists what the project protects, from what, and the rules
  that follow.
- [Debugging](debugging.md) explains logs, captures, the optional ares
  comparison workflow, and reproducible investigations.
- [Configuration reference](configuration.md) lists persistent files and
  environment overrides.
- [Modding](modding.md) explains package installation, code-hook restrictions,
  texture priority, and the developer smoke package.
- [Glossary](glossary.md) translates project terms into plain English.
- [Patch inventory](../patches/README.md) describes every local dependency
  patch.

## Existing evidence pages

These pages hold subsystem facts, measurements, and known limits. Read their
status line before relying on a historical measurement.

| Page | Use |
| --- | --- |
| [Frontend notes](recompfrontend.md) | Current settings, profiles, and migration limits. |
| [Automated harness](automation-harness.md) | Scenario format, replay timing, and oracle limits. |
| [Texture packs](TEXTURES.md) | Dump, decode, author, and package workflow. |
| [Track Lab](TRACK_LAB.md) | Experimental visibility and bounded geometry authoring. |
| [Track research](TRACK_MODDING_RESEARCH.md) | Historical track data map and unresolved hypotheses. |
| [Track index](TRACK_INDEX.md) | Circuit, menu, and developer-warp numbering. |
| [Race fields](race-fields.md) | Configurable competitors, relocated tables, grids and validation. |
| [Car differences](CAR_DIFFERENCES.md) | Vehicle identity and measurement notes. |
| [Car select info](car-select-info.md) | Optional car name and stats card, derivation and measurement. |
| [Race display](modern-hud.md) | The native race display: styles, parts, checks and limits. |
| [HUD notes](HUD.md) | Widescreen and HUD display-list evidence. |
| [Interpolation](interpolation.md) | Frame interpolation behavior and regression evidence. |
| [Camera sequences](camera-sequences.md) | Camera gate measurements and visual comparisons. |
| [Sky panorama](sky-panorama.md) | Sky motion, projection coverage and task-owned panorama extensions. |
| [No-LOD audit](no_lod_audit.md) | Historical LOD measurements and later addenda. |
| [Slip rumble](slip-rumble.md) | Experimental additive slide feedback, ownership and validation limits. |
| [Rumble audit](rumble-triggers.md) | Rumble discovery and Controller Pak coexistence evidence. |
| [Slip rumble research](slip-rumble-research.md) | GT64 implementation review and additive slip-feedback proposal. |
| [Automatic pit stops](automatic-pit-stops.md) | Guest source replacement, assistance and ROM parity tests. |
| [Guest-source candidates](guest-source-candidates.md) | Ranked migration shortlist and links to the guest bridge inventory. |
| [Vehicle selection source](guest-vehicle-select.md) | Complete selector replacements, ROM evidence and parity checks. |
| [Engine audio](engine-audio.md) | Procedural engine replacement, guest voice controls, tuning and tests. |
| [Vehicle update source](vehicle-source.md) | Complete race updater, guest input ownership and verification limits. |
| [Vehicle physics source](vehicle-physics-source.md) | Complete USA vehicle physics replacement, layouts, kept original behavior and parity fixtures. |
| [Game rate](native-tick-rate.md) | Opt-in 60 and 120 game updates a second, and how one update is spread over them |
| [Physics rate and handling](physics-rate.md) | Opt-in 60 and 120 Hz physics and tuning: the audit, measurements and blockers. |
| [Physics telemetry](physics-telemetry.md) | Read-only slip, load, engine and wall samples for host code and mods. |
| [Race/AI control source](race-ai-source.md) | Complete USA race/AI body replacement, layouts, cap seam and parity fixtures. |
| [Scene builder source](scene-builder-source.md) | Complete USA scene builder replacement, boundary evidence, layouts, host seams and parity fixtures. |
| [Tyre condition display](tire-display.md) | Optional race display of tyre wear: use, colours, guest boundary, tests and limits. |
| [2D dispatcher source](hud-dispatch-source.md) | Complete USA per-frame 2D dispatcher replacement, presentation seams and parity fixtures. |
| [Race frame source](game-flow-source.md) | Complete USA race frame state machine replacement, task order, host seams, parity fixtures and the menu-setup follow-on assessment. |
| [Main loop and game state source](game-states-source.md) | Complete USA main thread and state dispatcher replacements, host call order, and why a restored save state constrains them. |
| [Calls from guest source to the port](guest-host-seams.md) | Every host call by purpose, and the vanilla guest build without them. |
| [Race core source](race-core-source.md) | Shared contract, host seams, oracle method and limits of the race-core and menu-screen replacements. |
| [Race camera source](race-camera-source.md) | Complete USA race camera replacement: intro, pit, chase and cockpit views. |
| [Race setup source](race-setup-source.md) | Complete USA race setup replacement: rules, circuit loading, grid and triggers. |
| [Wall collision source](wall-collision-source.md) | Complete USA wall collision replacement and kept original behavior. |
| [Engine update source](engine-update-source.md) | Complete USA engine, gearbox and fuel replacement. |
| [Track trigger source](track-triggers-source.md) | Complete USA finish line, checkpoint, pit and sign trigger replacement. |
| [Object spawner source](object-spawn-source.md) | Complete USA object spawner replacement, and the brake part function it used to hide. |
| [Vehicle movement source](vehicle-motion-source.md) | Complete USA vehicle movement, suspension and ground contact replacement. |
| [Pace control source](pace-control-source.md) | Complete USA catch-up pace replacement for players and computer cars. |
| [Race helper source](race-helpers-source.md) | USA race and menu functions: contact solver, rev counter, pit crew, cloth, asset unpacker, object pools, brake part, shadows, car pose, ground queries, readouts, pit stations, task submit and best times. |
| [Waypoint progress source](route-progress-source.md) | Complete USA waypoint, wrong-way, tunnel and lap percentage replacement. |
| [Menu screens source](menu-screens-source.md) | Complete USA menu, records, results and standings screen replacement. |
| [Menu code source](menu-code-source.md) | USA menu buttons, text, pictures, panels, title and Controller Pak screens. |
| [Pit scene source](pit-scene-source.md) | USA pit stop scene, animated crew and gauges. |
| [Contact math source](contact-math-source.md) | USA contact search, response and vector math. |
| [Geometry and race helper source](track-geometry-source.md) | USA geometry, small race helpers, boot threads and empty functions. |
| [Save code source](save-code-source.md) | USA save menus, save data and Controller Pak file library. |
| [Audio code source](audio-code-source.md) | USA audio thread, sequence and sound players and synthesizer. |
| [Device manager source](device-code-source.md) | USA task scheduler, pads, serial ports and the threads between the game and the devices. |
| [Math library source](math-library-source.md) | USA matrices, trigonometry and 64-bit integers. |
| [System library source](system-library-source.md) | USA threads, messages, interrupts and devices. Reference source that the port does not link. |
| [Cheats](cheats.md) | Live cheat toggles, reference review, native seams and tests. |
| [Analog throttle](analog-throttle.md) | Throttle bridge measurements and tests. |
| [Analog brake](analog-brake.md) | Brake bridge measurements and tests. |
| [Native option screens](native-options-menu.md) | Port settings on the game's own OPTIONS screens, and the menu item renderer source. |
| [Menu stick sensitivity](menu-input.md) | Opt-in pre-race menu analog-stick scaling. |
| [Steering response](steering.md) | Measured steering chain and the opt-in game deadzone and direct response. |
| [Controllers and input](controllers.md) | Current input path and guest-layout evidence. |
| [Gyro steering research](gyro-steering-research.md) | Racing recomp comparison, Android sensors, and race-only gates. |
| [Player names](player-names.md) | Driver-name persistence notes. |
| [Android guide](ANDROID.md) | ARM64 build, launcher, signing, and device limits. |
| [Japanese cartridge](japanese-rom.md) | Experimental *Super Speed Race 64* identity, code layout and symbol table. |
| [Japanese weather](jp-weather.md) | Race-slot weather discovery, AI parameter findings and unresolved mod integration. |
| [Rain rendering](rain.md) | Retro and Modern wet-race effects, producer ownership and rendering limits. |

## Reference pages

- [Ray-tracing plan](ray-tracing-plan.md) compares RaceWave46's custom renderer
  with this port and records the original plan for optional sunlight shadows.
- [Ray-traced shadows](rt-shadows.md) records the experimental, opt-in
  production path and its pre-alpha status, the validated circuits, modes and
  cars, the native fallback rules, GPU cost and the unsupported scenes and
  backends.
- [Circuit 1 RT provenance](rt-provenance.md) records stationary one/two-view
  light checks, exact native overlay records, material counterexamples and the
  remaining receiver/caster gate.
- [Presented RT material evidence](rt-material-evidence.md) records fenced GPU
  geometry/material admission, the production caster/receiver policy, native
  overlay contrast and exact overlay pixel differences.

- [Mod support comparison](mod-support-research.md) records the Banjo and
  Donkey Kong runtime, frontend, and authoring patterns used by this integration.
- [Mod game interface](mod-api.md) defines versioned guest data, lifecycle
  events, racer extensions and private utility stores.
- [Gameplay extension design](gameplay-extension-seams.md) proposes capability
  discovery and stable named seams, with a pit-setting example and ROM limits.
- [Mod loader audit](mod-loader-audit.md) records A21 coverage,
  peer comparisons, and the actual prerequisites for the JP gameplay mods.

- [Peer-project comparison](peer-projects.md) records durable documentation
  patterns from official reference projects and marks hands-on claims that have
  not been checked.
- [Patch inventory](../patches/README.md) records local dependency and renderer
  boundaries. A generic dependency change is compared with upstream and recorded
  there, not as an issue on the upstream project.

## Status words

Every technical page should distinguish these states:

- **Confirmed**: supported by current source, a checked-in fixture, or a
  reproducible measurement.
- **Experimental**: implemented, but its contract or coverage is still narrow.
- **Historical**: useful evidence from an earlier branch, build, or experiment.
- **Inferred**: a reasonable explanation that still needs a direct measurement.
- **Unverified**: not checked in this worktree.

The source, tests, and reviewed pull request are the project record. AI tools
may help draft and analyze changes, but an issue or external project page is
not a substitute for checking the current repository.
