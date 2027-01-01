# Configuration

The [Cheats tab](cheats.md) offers immediate, session-only toggles. Cheats start
disabled on each launch and are not saved to a configuration file.

The game creates its configuration on first launch. The in-game frontend is
the normal editor. The game's own OPTIONS screens offer
[the main settings](native-options-menu.md) and write the same file. On Android, the launcher can also edit resolution,
anti-aliasing, frame-rate mode and manual frame rate before Play; both write
the same `graphics.json`. Direct JSON editing is useful for advanced options
and diagnosis.

The hidden `debug_mode` boolean in `general.json` enables the frontend RmlUi
debugger only when explicitly set to `true`; it defaults to `false` and requires
a restart. See [Debugging](debugging.md#frontend-rmlui-debugger).

## Where files live

By default:

- Windows: %LOCALAPPDATA%/LamborghiniRecomp
- Linux: $XDG_CONFIG_HOME/LamborghiniRecomp, or
  ~/.config/LamborghiniRecomp
- portable mode: beside the executable

Portable mode is enabled by --portable, LAMBO_PORTABLE=1, or an empty
portable.txt beside the executable. A launcher can instead select one data
folder with --data, --data-dir, or RECOMPLAUNCHER_DATA. That folder then owns
settings, saves, mods, logs, crash reports, and the default save-state file.

The main configuration and save files are:

| File | Owner | Purpose |
| --- | --- | --- |
| graphics.json | port and runtime | Graphics, window, texture, camera, fog, and draw-distance settings. |
| controls-framework.json | RecompFrontend | Current controller profiles and bindings, and which one-time updates they have had. |
| gamecontrollerdb.txt | player | Optional [custom SDL controller mappings](controllers.md#custom-controller-mappings) loaded at startup. |
| controls.json | legacy port import | Read as an import source when the framework profile does not exist. It is not the current writer. |
| retroachievements.json | port | RetroAchievements user name and sign-in key. Keep it private. See [RetroAchievements](achievements.md#your-account-details). |
| player.json | port | Player name and player identity. |
| pedals.json | legacy import | Fills pedal values the Driving page has not stored yet, so previously saved settings survive the merge. It is not the current writer. |
| driving-controls.json | frontend/port integration | Pedal bindings, opt-in [steering response](steering.md) settings, plus default-off gyro steering, tuning, auto-accelerate, the race camera, and [force feedback](force-feedback.md). |
| mods.json | runtime | Enabled mods and package order. |
| mod_config/ | runtime | Individual mod configuration. |
| general.json | frontend | General settings. Also keeps a copy of the Player Name, Show launcher at startup, Skip copyright screen, Slip rumble, Menu stick sensitivity and Button icons options. |
| lambo_controller_pak.p1.mpk … lambo_controller_pak.p4.mpk | port | The four per-controller-port 32 KiB Controller Pak save images. |
| lambo_controller_pak.mpk | port | Legacy port-one image. It is read as a fallback and kept for compatibility. |

Logs use the state directory, not the Linux config directory:

- Windows: `%LOCALAPPDATA%/LamborghiniRecomp/logs`
- Linux: `$XDG_STATE_HOME/LamborghiniRecomp/logs`, or
  `~/.local/state/LamborghiniRecomp/logs`
- portable mode: `logs/` beside the executable
- `LAMBO_LOG_DIR`: explicit log directory

The LAMBO_GRAPHICS_CONFIG and LAMBO_CONTROLS_CONFIG variables can point at
specific files for testing. LAMBO_LOG_DIR changes the log directory.

Slip rumble (experimental) in General defaults off and persists as
`slip_rumble` in `graphics.json`. It adds slide feedback using the existing
Rumble Strength setting. See [scope and limitations](slip-rumble.md).

## Graphics file

Graphics preset in the Graphics tab changes many settings at once: Authentic 1997,
Low hardware, Modern 2026 or Ultra. [Presets and performance](presets-and-performance.md)
lists what each one sets. For a weaker PC, pick Low hardware.
A review prompt lists every value the preset can change before anything is
staged, grouped by its Graphics, Enhancements or Debug destination. Cancel
leaves the current setup unchanged.

Apply preset stages the renderer choices: 2x original resolution,
supersampling Off (1x), no anti-aliasing, original presentation rate and
standard colour precision. Resetting supersampling is an extra low-hardware
choice: it replaces a saved X2/X3/X4 choice, and supersampling is ignored while
resolution is Auto. The image will be less detailed and less smooth. Game speed
stays the same.

The reviewed preset still uses the Graphics footer. Discard cancels the staged
renderer choices, which include no car reflections, glow, colours, speed blur or
darker corners. Graphics Apply saves them and replaces five Enhancements
settings: Track detail, Draw distance and Smoke, sparks and flames are set to
Original, and Clearer fog in
3-4 player races and Sky in 3-4 player races are turned off. It also turns off ray-traced shadows, which are a Debug tab
option. Restore the five Enhancements choices in Enhancements, and ray-traced
shadows in Debug. After Apply, the selector returns to My settings.
Window size, controller settings, camera settings and texture packs are kept.
Launch-time environment overrides still take priority.

The standard renderer fields are written by the shared runtime schema:

| Key | Default or role |
| --- | --- |
| res_option | Auto; internal resolution follows the window. On Android it is also kept within a [pixel-rate budget](ANDROID.md#automatic-resolution-budget), with a [2x limit on one Adreno 615 system driver](ANDROID.md#adreno-615-startup-device-loss). |
| wm_option | Windowed. |
| hr_option | Clamp16x9; HUD edge behavior in widescreen. |
| api_option | Auto; the backend is selected at startup. |
| ar_option | Expand; widen the view instead of stretching it. |
| msaa_option | MSAA2X. |
| rr_option | Display; presentation can be smoother while game logic stays at its native rate. |
| rr_manual_value | Used when rr_option is Manual. |
| hpfb_option | Auto; high-precision framebuffer policy. |
| ds_option | X2/X3/X4 supersampling; Off (1x) disables it. Auto resolution ignores this setting. |
| developer_mode | RT64 developer overlay; toggled on the Debug tab. Requires restart. |

The port adds these keys:

| Key | Default | Effect |
| --- | --- | --- |
| window_width, window_height | 1600, 900 | Windowed size. The Graphics tab picks it from common desktop resolutions and the window resizes as soon as you apply; a size edited here directly shows as Custom in the picker and is kept until a preset is chosen. Picked while fullscreen? The new size is used when you leave fullscreen. |
| texture_pack | empty | Compatibility override: one RT64 loose pack or .rtz pack loaded at startup, ahead of Mods packs. Not shown in Settings; manage packs in the Mods tab and clear this key to migrate. |
| texture_dump | empty | Directory for runtime texture dumps. |
| widescreen_fog_match | true | Use the open one-player fog policy for three- and four-player views. |
| widescreen_sky_match | true | Draw the sky panorama in three- and four-player views. |
| wdc_scenery_brightness | 0.8 | How bright the scenery is on imported World Driver Championship tracks, from 0 to 1. 0 looks like that game. 1 looks like that game with its gamma option on. Cars and the HUD do not change. |
| race_cars | 6 | Total cars (2-16) in single-player races. Takes effect at the next race or championship; time trials, demos and multiplayer keep their original sizes. |
| automatic_pit_stops | false | Automatically operate the refuelling and tyre-change stick controls during a pit stop. |
| native_tick_rate | 30 | How often the game moves each second: 30, 60 or 120. 30 is the original game. Higher rates answer the controls sooner. Races keep their length. Needs a faster computer. See [game rate](native-tick-rate.md). |
| physics_rate | 30 | How often cars move each second: 30, 60 or 120. 30 is the original game. Higher rates move the tires in finer steps. Experimental: lap times stay about the same, but slides can differ. See [physics rate](physics-rate.md). |
| handling | original | Your car's grip: `original`, `grip` (15% more) or `loose` (15% less). |
| glancing_walls | false | Your car loses less speed along walls. Softer walls in Enhancements. |
| ai_pace_mode | "Original" | How the computer cars race you: "Original", "Fair" or "Rivals". See [computer drivers](rivals.md). |
| ai_skill | 100 | How good the Fair and Rivals drivers are, 50 to 120 percent. |
| slipstream | "Off" | "On" gives every car less wind close behind another one. |
| grid_order | "Original" | The order on the starting grid: "Original", "Random" or "Reverse". |
| reverse_circuits | "Win them" | "Win them" opens the reverse circuits as the game does. "Always open" opens them at once. See [race modes](race-modes.md). |
| mirrored | "Off" | "On" races on a mirror image of every course. See [race modes](race-modes.md). |
| time_trial_ghost | "Off" | The car to race against in Time Trial: "Off", "Best lap" or "Chosen". See [ghosts and replay](ghosts-and-replay.md). |
| race_replay | "Off" | "On" adds Watch replay and Photo mode to the pause menu, and a replay after the finish. See [ghosts and replay](ghosts-and-replay.md). |
| arcade_time_bonus | hard | Extra seconds at each Arcade checkpoint: `hard` (0, the original game), `moderate` (+2) or `easy` (+4). Shown as Original, +2 sec and +4 sec on the Arcade setup screen and in Enhancements. |
| hud_style | Original | What you see during a race: `Original`, `Modern`, `Minimal` or `Hidden`. Race display in Enhancements; applies immediately. See [race display](modern-hud.md). |
| remove_blue_hud_bar | false | Hide the decorative blue race HUD strip. Toggle Hide blue HUD bar in Enhancements; applies immediately. |
| car_select_info | false | Show the car's name and stats on the car select screen. Toggle Car details on car select in Enhancements; applies immediately. See [car select info](car-select-info.md). |
| tire_display | false | Show the condition of each tyre in races with pit stops. Toggle Tyre condition display in Enhancements; applies immediately. See [tyre condition display](tire-display.md). |
| menu_stick_sensitivity | 1.0 | Shown as a percentage in General's advanced settings. Multiplier on the pre-race menu analog-stick deflection; 1.0 = stock. |
| no_lod | true | Master switch for port-side removal of some stock distance reductions. |
| no_lod_circuit | [true,true,true,false,false,false] | Per-circuit expanded visibility-list choices, inactive while no_lod is false. |
| fog_scale | 1.0 | Global fog density multiplier. |
| fog_scale_circuit | six 1.0 values | Per-circuit fog multiplier. |
| draw_distance | 1.5 | Multiplier on the authored segment radius while no_lod is enabled. |
| draw_distance_circuit | six 1.0 values | Per-circuit draw-distance multiplier. |
| camera_distance_scale | 1.0 | Chase-camera distance multiplier. |
| camera_height_scale | 1.0 | Chase-camera height multiplier. |
| camera_fov_add | 0 | Extra field-of-view degrees. |
| camera_dynamic_fov | 0 | Degrees added to the view at top speed, 0 to 20. It rises between 80 and 320 km/h. |
| camera_chase_dynamics | false | The chase camera follows acceleration, braking and corners. |
| camera_shake_strength | 0 | Shake from kerbs, rough ground, landings and walls, 0 to 1. |
| camera_extra_views | false | Add the hood and bumper views to the ones that Select steps through. |
| rear_view_mirror | "Off" | "On" shows a mirror in the cockpit, hood and bumper views of a race for one player. See [rear-view mirror](rear-view-mirror.md). |
| show_launcher | false | Show the launcher instead of booting directly into the game. |
| skip_copyright_screen | false | Skip the copyright screen and go straight to the PRESS START screen. Takes effect on the next boot or reset. |
| rt_shadows | false | Ray-traced sunlight shadows, pre-alpha. Set on the Debug tab. Expect bugs and lighting issues. Off keeps the original car shadow. |
| rt_shadow_rays | 8 | Shadow quality on the Debug tab: 4, 8 or 16 rays per pixel. |
| rt_shadow_softness | 0.5 | Shadow softness on the Debug tab, in degrees. 0 gives hard shadow edges; the maximum is 5. |
| dynamic_resolution | "Off" | "On" lowers the resolution while the graphics card is too slow for the frame rate, and raises it again later. See [presets and performance](presets-and-performance.md). |
| performance_overlay | "Off" | "FPS only" or "Detailed" shows the speed of the game at the bottom of the screen. |
| engine_sound | "Detailed" | "Original" plays the engines of the N64 game. Restart the game after changing it. |
| hud_style | "Original" | The race display: "Original", "Modern", "Minimal" or "Hidden". See [race display](modern-hud.md). |
| showroom | "Original" | The car select screen: "Original" or "Modern". See [showroom](showroom.md). |
| quick_restart | "Off" | "On" adds RESTART to every pause menu and RACE AGAIN to the results. See [quick restart](quick-restart.md). |
| weather | "Original" | "Original", "Sunset", "Night", "Wet", "Wet night" or "Changing". See [weather](weather.md). |
| weather_round_1 to weather_round_12 | "Same" | The weather of a championship round. "Same" follows `weather`. |
| rain_style | "Modern" | Rain in wet races: "Off", "Retro" or "Modern". |
| rain_amount | 0.7 | How much rain falls, 0.1 to 1. Shown as a percentage. |
| rain_droplets | "On" | Drops on the picture in the rain. |
| custom_music | "On" | "Off" plays the game's songs even when the `music` folder has files. See [your own music](music.md). |
| main_volume, music_volume, engine_volume, environment_volume | 1 | Volumes, 0 to 1, on top of the game's own. |
| environment_sounds | "Off" | Tyres, wind and road noise. See [tyres, wind and tunnels](environment-audio.md). |
| tunnel_echo | "Off" | Engines and tyres echo in tunnels. |
| exhaust_pops | "Off" | The exhaust cracks when you lift off at high engine speed. |
| modern_vfx | "Original" | "Modern" has soft smoke and dust, wall sparks, exhaust flames and tire marks that stay. See [modern effects](modern-effects.md). |
| car_reflections | "Off" | Paint, windows and wheels reflect the sky and the sun in a race: "Off", "Subtle" or "Modern". See [car reflections](car-reflections.md). |
| post_bloom | "Off" | Glow around lights in a race: "Off", "Low", "Medium" or "High". See [post-processing](post-processing.md). |
| post_tonemap | "Original" | Colours of the race picture: "Original", "Filmic" or "Vibrant". |
| post_motion_blur | 0 | Blur at the edges at speed, 0 to 1. Shown as a percentage. |
| post_vignette | false | Darken the corners of the race picture. |
| hdr | false | HDR output, experimental. Has an effect only on a display with HDR turned on. See [HDR output](hdr.md). |
| hdr_highlights | 0.5 | How much of the extra brightness the brightest areas use. Shown as a percentage. |
| hdr_paper_white | 200 | Brightness of the menus and of normal white, in nits. |
| hdr_peak_brightness | 0 | Brightest value sent to the display, in nits. 0 uses what the display reports. |

Settings shows some of these keys in a simpler form:

| Setting | Keys it writes |
| --- | --- |
| Track detail: Original | `no_lod` false; `no_lod_circuit` is kept |
| Track detail: Enhanced | `no_lod` true, `no_lod_circuit` at its default |
| Track detail: Maximum | `no_lod` true, all six `no_lod_circuit` entries true |
| Draw distance: Original, Far, Very far, Unlimited | `draw_distance` 1.0, 1.5, 3.0, 0 |
| Fog, camera Distance and Height | the matching multiplier, with 1.0 shown as 100% |

A `no_lod_circuit` list or `draw_distance` set by hand to anything else shows as
Custom. It is kept until you pick another choice. Picking Custom again before
you close the game brings it back.

Camera distance, height, and FOV settings apply during player race countdowns
and driving, so the configured framing is already in place before GO.
Intro cinematics, results, and title-screen demos retain authored values.
Pausing a race keeps its configured framing.

Invalid or missing values fall back to defaults. The file is merged and
rewritten with known keys. Keep a backup before hand-editing it.

The loader starts with defaults, reads the selected JSON file, and preserves
unknown keys when it writes the file back. The `LAMBO_GRAPHICS_CONFIG` variable
selects a different JSON file. The environment overrides listed below take
precedence for their individual settings; they are useful for tests and
captures and are not saved back to JSON. `--portable`, `LAMBO_PORTABLE`, and a
`portable.txt` marker choose the directory before the file is selected.

Known bounds are intentionally small and practical: window size is 320..7680
by 240..4320; fog scale is clamped to 0..8; positive draw distance is clamped
to 0.1..100, while zero or a negative value means unlimited; camera distance
and height scales are clamped to 0.2..3; and the added camera FOV is clamped
to -20..60 degrees, the speed view to 0..20 and the camera shake to 0..1; menu stick sensitivity is clamped to 1..2.5; shadow rays
snap to 4, 8 or 16 and shadow softness is clamped to 0..5 degrees; HDR
highlights are clamped to 0..1, HDR paper white to 80..500, and HDR peak
brightness snaps to 0, 400, 600, 800, 1000, 1500, 2000 or 4000. The per-circuit
arrays have six entries. Other enum names
and shared-runtime fields should be changed through the frontend unless a
developer is testing a specific JSON value.

## Driving controls file

driving-controls.json is written by the Driving tab. It holds pedal
calibration, gyro steering and auto-accelerate, and the steering response and
camera keys below. Steering settings are global for player one and stored with the Driving
tab, like the pedals: the live race stick does not pass through per-controller
profiles. Out-of-range values are clamped when they are applied. Every default
is the original game. See [Steering response](steering.md).

| Key | Default | Range | Meaning |
| --- | --- | --- | --- |
| steering_direct | false | true/false | Use the game's curve directly, without its slew limit and speed stages. |
| steering_game_deadzone | 4 | 0..20 | Stick units the game ignores at center; 4 is the original value. |
| steering_sensitivity | 1.0 | 0.25..1.0 | Fraction of stick travel passed to the game. |
| steering_exponent | 1.0 | 0.5..3.0 | Input response exponent; above 1 is finer near center. Ignored in direct mode. |
| steering_smoothing | false | true/false | Rate-limit shaped steering input. |
| steering_smoothing_attack | 8 | 1..80 | Stick units per update while turning further into a corner. |
| steering_smoothing_release | 16 | 1..80 | Stick units per update while returning toward center or reversing. |
| wheel_feedback | false | true/false | [Force feedback](force-feedback.md) in a steering wheel. |
| wheel_strength | 0.5 | 0..1 | Share of the wheel's full force. |
| wheel_damping | 0.2 | 0..1 | Resistance to turning the wheel. |
| wheel_deadzone | 0.0 | 0..0.3 | Turning forces below this share are left out. |
| wheel_reverse | false | true/false | Turn the forces the other way. |
| trigger_rumble | false | true/false | Motors in the triggers of Xbox controllers. |
| adaptive_triggers | false | true/false | Resistance in the DualSense triggers. |

The `LAMBO_STEERING_*` variables in the developer table below override these
values for one run and are not saved.

The [race camera](controllers.md#camera) keys apply to every player:

| Key | Default | Range | Meaning |
| --- | --- | --- | --- |
| camera_stick | true | true/false | The right stick turns the camera in a race. Off gives it back to the C buttons. |
| camera_view_button | true | true/false | Select, or V on a keyboard, changes the view in a race. Off makes Select open Settings, and V does nothing. |
| camera_sensitivity | 1.0 | 0.25..2.0 | Turning speed. 1.0 is 170 degrees a second at full stick. |
| camera_deadzone | 0.25 | 0..0.6 | Share of the right stick's travel that leaves the camera alone. It applies after the general stick deadzone. |
| camera_return | true | true/false | The camera goes back behind the car a second after the stick is let go. Off keeps it until the view changes. |
| camera_invert_x | false | true/false | Reverse left and right. |
| camera_invert_y | false | true/false | Reverse up and down. |

## Environment overrides

Set drawing and camera overrides before starting the game. Fog/sky match,
no-LOD, fog scale, draw distance, camera distance/height/FOV, and menu stick
sensitivity overrides are captured at configuration load. They keep priority
over saved settings until the next launch. The in-game settings still update
live when their environment override is absent.

These are the stable player-facing variables supported by the current source:

~~~text
LAMBO_GRAPHICS_CONFIG
LAMBO_CONTROLS_CONFIG
LAMBO_LOG_DIR
LAMBO_PORTABLE
LAMBO_HANDHELD
LAMBO_LAUNCHER
LAMBO_TEXTURE_PACK
LAMBO_TEXTURE_DUMP
LAMBO_FOG_MATCH_1P
LAMBO_SKY_MATCH_1P
LAMBO_NO_LOD
LAMBO_FOG_SCALE
LAMBO_DRAW_DISTANCE
LAMBO_CAMERA_DISTANCE_SCALE
LAMBO_CAMERA_HEIGHT_SCALE
LAMBO_CAMERA_FOV_ADD
LAMBO_MENU_STICK_SENSITIVITY
LAMBO_RT_SHADOWS
LAMBO_HDR
LAMBO_CONTROLLER_PAK_FILE
LAMBO_PLAYER_CONFIG
~~~

`LAMBO_RT_SHADOWS=1` or `0` is captured at launch and overrides the saved
`rt_shadows` value until the next launch. While it is set, the Debug checkbox
can still write the saved value, but the override decides whether ray-traced
shadows are requested. It also wins over the Low hardware preset's saved
`rt_shadows=false` change. See [Ray-traced sunlight shadows](rt-shadows.md).

`LAMBO_HANDHELD=1` or `0` decides whether the first start uses the
[Steam Deck settings](steam-deck.md). It does nothing once `graphics.json` exists.

`LAMBO_HDR=1` or `0` overrides the saved `hdr` value in the same way. The other
HDR settings still apply live.

Developer-only variables are separate from the player settings contract. The
most useful ones are:

| Variable | Purpose |
| --- | --- |
| `LAMBO_HEADLESS` | Skip the window and use the diagnostic path. |
| `LAMBO_MODERN_INPUT` | Inject a button and stick value for a harness run. |
| `LAMBO_INPUT_PULSE` | Send a timed button pulse for menu navigation. |
| `LAMBO_WARP`, `LAMBO_WARP_MODE`, `LAMBO_WARP_DIFFICULTY` | Start a controlled race. |
| `LAMBO_WARP_REVERSE` | Set a controlled race's direction: 0 forward, 1 reverse. |
| `LAMBO_RACE_CARS` | Override the next eligible race's total field size (2..16). |
| `LAMBO_RA_HOST` | Use another RetroAchievements server, such as the [test server](achievements.md#test-without-an-account). |
| `LAMBO_AUTOPILOT` | `1` drives player one's car along the road, for races of a test that need no recording. |
| `LAMBO_CHAMPIONSHIP` | Start the season in this file, in the form of `championship.json`. See [race modes](race-modes.md). |
| `LAMBO_QUICK_RESTART_AT` | Restart the race after these numbers of updates, such as `60,200`. Needs `quick_restart`. |
| `LAMBO_WEATHER_TIME` | Fix the time of day of dynamic weather for a capture. See [weather](weather.md). |
| `LAMBO_AUDIO_DUMP` | Record the mixed sound of a headless run to this WAV file. It holds sound from the game: do not publish it. |
| `LAMBO_INPUT_RECORD`, `LAMBO_INPUT_REPLAY` | Record or replay input. |
| `LAMBO_INPUT_START_STATE`, `LAMBO_INPUT_START_DELAY`, `LAMBO_INPUT_EXIT_ON_END` | Control replay start and exit. |
| `LAMBO_CAMERA_ORBIT` | Fix the race camera's angles for a capture: `yaw:pitch` in degrees, such as `60:10`. Positive turns right and looks down. Pitch is clamped to -60..60. Anything else is ignored. |
| `LAMBO_CAMERA_VIEW` | Fix the race view for a capture: 0 in car, 1 close, 2 far, 3 high, 4 wide, 5 hood, 6 bumper. Anything else is ignored. |
| `LAMBO_CAMERA_DYNAMIC_FOV`, `LAMBO_CAMERA_CHASE_DYNAMICS`, `LAMBO_CAMERA_SHAKE_STRENGTH`, `LAMBO_CAMERA_EXTRA_VIEWS` | Override the setting of the same name. |
| `LAMBO_TRACK_PATCH` | Load a Track Lab correction package. |
| `LAMBO_ANALOG_THROTTLE`, `LAMBO_ANALOG_BRAKE` | Inject pedal values. |
| `LAMBO_STEERING_DIRECT` | `1` or `0` forces direct steering response on or off. |
| `LAMBO_STEERING_DEADZONE` | Override the game steering deadzone (0..20). |
| `LAMBO_STEERING_SENSITIVITY` | Override steering gain (0.25..1). |
| `LAMBO_STEERING_EXPONENT` | Override steering response exponent (0.5..3). |
| `LAMBO_STEERING_SMOOTHING` | `1` or `0` forces steering smoothing on or off. |
| `LAMBO_STEERING_ATTACK` | Override smoothing attack rate (1..80). |
| `LAMBO_STEERING_RELEASE` | Override smoothing centering rate (1..80). |
| `LAMBO_PHYSICS_RATE` | Override the physics rate for this run: 30, 60 or 120. |
| `LAMBO_NATIVE_TICK_RATE` | Override the game rate for this run: 30, 60 or 120. |
| `LAMBO_ENGINE_AUDIO` | Overrides `engine_sound` for one launch: `1` is Detailed and `0` is Original. See [engine audio](engine-audio.md). |
| `LAMBO_ENGINE_AUDIO_TRACE` | Log engine start/update controls when debug logging is enabled. |
| `LAMBO_FEEDBACK_TRACE` | Set to `1` to log the [force feedback](force-feedback.md) of player one. Needs `--verbose`. |
| `LAMBO_STEERING_TRACE` | Write one CSV row per player-one steering update to this path. |
| `LAMBO_RACE_DL_DUMP`, `LAMBO_MENU_DL_TRACE`, `LAMBO_MENU_DL_DUMP` | Capture display-list diagnostics. |
| `LAMBO_DL_INSPECT`, `LAMBO_DL_RENDER_STATE`, `LAMBO_DL_RENDER_OUT`, `LAMBO_DL_RENDER_SCREENS` | Inspect or capture the headless renderer. |
| `LAMBO_PAK_TRACE`, `LAMBO_INPUT_PROBE`, `LAMBO_CAR_TRACE` | Trace guest bridges. |
| `LAMBO_FAKE_GPU` | Reproduce a graphics-driver advisory without changing the device. |
| `LAMBO_CRASH_TEST`, `LAMBO_THREAD_TRACE` | Exercise crash and thread diagnostics. |
| `LAMBO_RT_SHADOW_FAULT=as` | Corrupt one ray-traced shadow caster range to prove the native-shadow fallback. |
| `LAMBO_RT_CAPTURE_KEEP_MSAA` | Keep the configured anti-aliasing during RT swapchain capture. |
| `LAMBO_RT_CAPTURE_KEEP_COLOR` | Keep the configured high-precision colour setting during RT swapchain capture. |
| `LAMBO_RT_SHADOW_DEBUG=<1-4>` | Show one ray-traced shadow term on receivers: 1 transmission, 2 open sky, 3 contact, 4 what remembered scenery changes (red channel with it, green and blue without). |
| `LAMBO_RT_SHADOW_CONTACT`, `LAMBO_RT_SHADOW_CONTACT_DISTANCE` | Contact shadow strength (default 0.55) and reach in renderer units (default 1.6). |
| `LAMBO_RT_SHADOW_SKY_DISTANCE`, `LAMBO_RT_SHADOW_SKY_OPEN` | Reach of the open-sky test (default 30, 0 disables it) and the open-sky fraction that keeps the full sun shadow (default 0.5). |
| `LAMBO_RT_SHADOW_CACHE=<0-2>` | Remembered static scenery: 0 off, 1 on (default), 2 trace only remembered scenery in place of the presented world, to check its coverage. |
| `LAMBO_TEST_RESIZE=<frame>:<W>x<H>` | Resize the window once at an input-replay frame. |

These variables are for developers. They are not a stable player settings
contract and may change with the harness.

## Command-line options

Windows and Linux launchers can pass flags directly to `lamborghini_modern`
(`lamborghini_modern.exe` on Windows).

| Flag | Effect |
| --- | --- |
| `--rom PATH` / `--game PATH` | Load the specified USA ROM. A positional ROM path also works. |
| `--fullscreen` / `--windowed` | Choose the initial window mode for this run. |
| `--play` / `--launcher` | Boot directly into the game or show the built-in launcher for this run. |
| `--data-dir PATH` / `--data PATH` | Use a directory for this profile's settings, saves, mods, and logs. The game creates it if needed. |
| `--no-update-check` | Accepted for launcher compatibility. The port does not run a self-update check. |
| `--portable` | Store data beside the executable. Use this or `--data-dir` / `--data`. |
| `--import-save PATH` | Import a Controller Pak save into the active profile. |
| `--controller-pak PATH` | Use a Controller Pak file directly. Use this or `--import-save`. |
| `--track-patch PATH` | Load a Track Lab `.altrk` file. |
| `--console` | Enable terminal logging on Windows. |
| `--verbose`, `--log-level LEVEL` | Enable debug logging or choose `error`, `warn`, `info`, `debug`, or `trace`. |
| `-h`, `--help`, `--version` | Print usage or the version and exit without starting the game. |

Relative paths start from the working directory. Quote paths containing spaces.
Path options accept `--flag=PATH`, which also works for a path starting with a
dash. Use `--` before a positional ROM path starting with a dash. With no ROM
argument, the game checks the working directory, then the executable directory.
On desktop, if neither directory has the ROM, the game checks for a verified
copy in the current data folder. If it still needs a ROM, it offers a file
picker and saves a verified copy in that data folder. Headless runs require
the default ROM or an explicit ROM path.

`--play` and `--launcher` take priority over `LAMBO_LAUNCHER` and the saved
launcher preference. The startup flags leave the saved preferences in place.
If you pass both window modes or both startup modes, the last one wins.

Command-line flags are the stable launcher/player surface. Harness-only
execution controls deliberately stay in the developer environment rather than
duplicating them as flags: use `LAMBO_WARP*` for a race jump, `LAMBO_STATE_*`
for a developer RAM snapshot, `LAMBO_MODERN_MAX_VIS` for a frame budget, and
`LAMBO_INPUT_*` for recording or replay. A raw numeric game-state jump is not
a supported safe operation because the port's deterministic state entry is a
settled RAM snapshot or an explicit warp. Window size, aspect, fullscreen and
presentation settings remain normal graphics settings or the stable window-mode
flags above rather than test-only command-line aliases.

`--data-dir` or `--data` takes priority over portable mode from the environment
or a marker file, and over the environment paths for graphics, controls, the
player name, the Controller Pak, and logs. `--controller-pak` can still select
an individual save file when you use `--data-dir` or `--data`.

The graphics API takes effect on the next launch. The texture-pack path also
needs a restart. Window size, window mode and enhancement values that the
frontend marks as live can be applied while the game is running. Use
Apply/Discard where the frontend shows those buttons.

## Save formats

The game uses a Controller Pak. The port can import raw 32 KiB .mpk/.pak,
four-port .mpk, Mupen64Plus-Next .srm, and DexDrive .n64 containers. Each
controller port now writes its own image: `lambo_controller_pak.p1.mpk` through
`lambo_controller_pak.p4.mpk`. An older `lambo_controller_pak.mpk` remains a
port-one read fallback; the first port-one save writes its loaded contents into
the new image without rewriting the legacy file. `--import-save` leaves the
source untouched and backs up an existing port-one save before replacing it.

`--controller-pak PATH` and `LAMBO_CONTROLLER_PAK_FILE` keep their exact-file
contract for port one. Ports two-four then use sibling files formed by inserting
`.p2`, `.p3` or `.p4` before the extension.

The port does not use a 2 KiB cartridge EEPROM file for this game.
