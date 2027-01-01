# Shared configuration frontend

Status: current integration as described by src/ui and the checked-in frontend
patch. Platform support is defined by README.md and BUILDING.md.

The verification paragraphs below describe the frontend migration checks and
their limits. They are not a replacement for a build or launch result.

The game now uses RecompFrontend's settings modal, controls editor, navigation,
player assignment and input profiles. `src/ui/lambo_frontend.cpp` is the host adapter;
`lambo_frontend_settings.cpp` registers the port's additional settings. RT64 rendering,
game-specific geometry/fog/camera fixes, replay and the guest input-release barrier remain
owned by the port.

Open settings with F1 or the Toggle Menu binding. Its defaults are Escape on keyboard and
the controller menu button. The same overlay is rendered in fullscreen. It is the only
complete settings surface: the Windows build has no native menu bar, so every option below
is reached here. The game's own OPTIONS screens offer [the main ones](native-options-menu.md)
and share the same saved values. Inside it the keyboard defaults are Return to accept, F2 to go back, F to
apply, and F3/F4 to switch tabs. On a controller the D-pad or left stick moves focus,
South (A) accepts, West (X) goes back, and the shoulder buttons switch tabs. Menu actions
use the same controller profile the overlay opens with, so a pad can open and navigate the
overlay before it is assigned to a player. Keyboard menu actions use player one's keyboard
profile because SDL key events carry no keyboard identity. The bindings can be changed in
Controls. F11 and Alt+Enter still toggle fullscreen, and the window's own close button and
Alt+F4 still exit.

### Header layout

The settings header keeps Reset, Quit and Close at its right edge. When the tab labels are wider
than the space left, they wrap onto a second row instead of pushing the buttons out of the
modal (patch 0032). Focus order and tab switching follow the tab list, not the rows: Left
and Right walk every tab, and the last Right leaves the tabs for Reset during play. The shoulder
buttons follow the same header order (patch 0098): they switch tabs, then move onto Reset (when
enabled), Quit and Close, wrapping between the header actions and the tab list. Down from either row
should move into the page, because navigation follows the tab list rather than positions
(Inferred from `ui_document.cpp`, not played).

Status: **Confirmed** on native Windows for the layout. RT64 captures of the open overlay
at 1066x580 and 2560x1440 show the eight current tabs on one row and, in a throwaway build
with twelve tabs, two rows with Quit and Close inside the modal at both sizes. Those
captures were made with this hunk inside a larger local frontend patch that also changed
keyboard menu keys; the layout hunk is byte-identical. Keyboard and mouse interaction with
the wrapped header was checked only in that larger build, so it is **Unverified** with
patch 0032 alone.

### Reset game

The circular-arrow button beside Quit returns to the title screen in the same
window and process. It is disabled before a game starts. Reset opens a
confirmation with Cancel focused;
Back cancels through the shared prompt. Confirming loses unsaved game progress
and unapplied settings. Saved progress and controller mappings are retained.

The port replaces the default header actions in `lambo_frontend.cpp`. It uses
the existing icon buttons and header layout, so visual order and keyboard or
controller navigation order agree. No frontend dependency patch is required.
Before play, header Quit posts `SDL_QUIT` to the host's safe exit pump, just
like launcher Quit. During play, it uses the shared quit confirmation, whose
affirmative action posts the same event. Header callbacks must not tear down
the runtime directly while game and renderer threads can still be alive.

The frontend only queues a request. `lambo_reset_tick` consumes it on the game
thread before the top-level dispatcher (`func_800028D0`, USA `0x80001CD0`).
Boot and race loading finish first. Outstanding graphics tasks then drain
through the same nonblocking boundary used by the race-loader fence. Reset
runs the retail audio stop/drain pair and sets the guest game-state halfword
to 3. The dispatcher's normal title initializer reloads the title assets,
resets the attract timer and advances to state 4. Runtime threads, the renderer,
Controller Pak, controller assignments and host settings remain alive.

The bridge accesses the USA signed 16-bit game state at `0x800CE6AC` and
outstanding-task count at `0x80098270` using the guest byte order. It waits in
boot/loading or unknown states without modifying guest memory. This is a
game-specific return-to-title transition; a future decompiled dispatcher should
replace the fixed-address bridge with a typed transition.

`lambo_reset_tests` checks request coalescing, deferred loading, task draining,
audio ordering, repeated resets and absence of early guest writes. The ROM test
pins the retail transition instructions.

Native Windows D3D12 checks returned from a one-player race and the game menus
to the title, accepted Start afterward, and kept the process and window handles
unchanged. Confirmation, default Cancel, keyboard header navigation and repeated
resets were checked. The native bridge also compiles for Android ARM64. Linux,
Android device execution and physical-controller reset remain **Unverified**.

Controls > Assign players binds devices to N64 ports 1-4. At startup, player one
uses the connected legacy preferred controller, or the first available controller, with
keyboard fallback when no controller is available. Assign controllers explicitly
before multiplayer. Separate keyboard-player profiles can be configured, but players 2-4
start unbound to avoid overlapping keys. Device assignments are session-local; mappings and
controller profile choices persist.

## Startup launcher

The port-owned paddock menu (`src/ui/lambo_launcher_menu.cpp`) places the
POOTERMAN logo in a black rail beside six numbered actions: Start Engine,
[Quick race](quick-race.md), Settings, Mods & texture packs, Controls & players, and Quit. The rail footer
shows the validated USA ROM and the runtime project version. The logo supplies
the wordmark; no repeated title or port description is needed.

The row buttons use the shared keyboard and controller navigation, with wrapping
up/down navigation. Start Engine is focused when the launcher opens and keeps the
`StartupController::request_play` gate. Mods and Controls open their existing
settings tabs; Assign players remains inside Controls. Quit posts `SDL_QUIT`
to the host pump, using the window-close shutdown path before the game starts.

The builder uses the frontend's asset resolver and queued image bytes. CMake
copies `assets/frontend` into the executable's `assets` directory. The Android
script stages that native `assets` tree into APK assets as well; this path was
checked in source, but an Android package was not built or played. The logo
follows the same path as the other frontend assets. Missing or unreadable art
falls back to the menu and status text.
Distribution permission and the POOTERMAN credit still require maintainer
confirmation before merging. The existing documentation image is not evidence
of release distribution rights.

An explicit viewport height gives the rail spacer room to keep the status
footer visible. Row height lifts the framework button's single-line clamp.
All sizing uses the frontend's density-independent units; the menu list has a
maximum width and can shrink with the window. Focused rows scroll into view
when the list overflows. No RecompFrontend fork is needed.

At viewport widths of 1000 density-independent pixels or less, the artwork rail
is hidden and the action panel uses 24dp padding. A compact footer keeps the app
name, version and ROM status available. The shipped RCSS owns this breakpoint;
it responds to window resizing and display density. `lambo_launcher_layout_tests`
checks the actual stylesheet in RmlUi at both sides of the breakpoint and three
densities. This is a layout-rule test, not a rendered screenshot or input test.

Native Windows layout is **Confirmed** in the
[1600x900 capture](images/launcher-paddock-1600.png) and
[2560x1440 capture](images/launcher-paddock-1440.png). Keyboard activation of
all five destinations, game boot, and launcher Quit (exit code 0) were checked.
The [800x600 capture](images/launcher-paddock-800x600.png) and
[600x900 capture](images/launcher-paddock-600x900.png) show the **historical** split
layout. Wrapped rows stayed separate and keyboard focus scrolled Quit into view
before activation. Both sizes were checked in that native Windows build; the new
compact layout has not yet had a rendered interaction check.
Physical-controller navigation and other platforms remain **Unverified**.

`lambo_launcher_menu_tests` checks row order, copy, all destination effects,
and both accepted and rejected Start Engine gates.
`lambo_frontend_asset_url_tests` reproduces the Windows document-source error
and checks valid relative icon paths, UTF-8, parent segments and POSIX paths. `lambo_frontend_debugger_tests`
injects a real RmlUi diagnostic with a no-render adapter and checks logger
delivery, beacon absence or visibility, the inspector toggle, shutdown, and
focus on small navigation documents; it needs no ROM, window, or GPU. The shared
`lambo_frontend_settings_tests` covers menu bindings, player assignment, and
configuration. Native visual and input checks are recorded in the pull request;
physical-controller and other-platform results must be stated separately.

Patch 0031 normalizes the framework document source to RmlUi URL syntax. A
Windows drive path previously produced a malformed-protocol error and the
debugger's red `!` beacon. Forward slashes and RmlUi's `|` drive separator keep
relative assets openable without suppressing debugger errors. The pinned
frontend and [current upstream source](https://github.com/N64Recomp/RecompFrontend/blob/main/recompui/src/core/ui_context.cpp)
still pass native filesystem text here (compared 2026-10-08); this is a local
generic fix, not an upstream-supported change. Fresh native captures have no
beacon. The supported Windows build, URL regression and settings tests passed.
Other platform runtime checks remain unverified.

## Frontend debugger

The frontend debugger is off by default, so its red `!` beacon cannot reach a
player build. Patch 0037 gates debugger initialization, the F8 toggle, and
shutdown on the existing hidden `debug_mode` option in `general.json`, which
defaults to `false`. Set it to `true` and restart to get the inspector; F8
toggles it. No log filter was added, so UI diagnostics still reach the system
logger in both modes.

The option is sampled once when the frontend starts, so a mid-session change has
no effect. It is separate from the Debug tab's developer overlay, which is a
renderer diagnostic and shows no UI elements.

Status: **Unverified** in a played build. The two `lambo_frontend_debugger_tests`
cases drive the real debugger through a no-render adapter, so logger delivery,
beacon visibility, the toggle, shutdown, and focus on small navigation documents
are covered. `lambo_frontend_settings_tests` covers the option itself: a
hand-edited `general.json` must load the flag, the flag must default to off
before the file is read, and a General save must not drop it. The rendered
launcher and settings pages were not navigated in either mode, and no full game
build or top-level configure was run.

## Touch input

Status: **Experimental**. The menus accept touch on Android and on any SDL
platform that reports touch, such as a desktop touch screen.

SDL turns the first finger into mouse events, so a tap selects as a click does.
Patch 0068 adds what a mouse does not need:

- A vertical drag of more than 20 density-independent pixels scrolls the nearest
  vertically scrollable list under the finger. Mostly horizontal motion does not.
- Once a drag scrolls, releasing it does not click the row it started on.
- A release faster than 0.3 density-independent pixels per millisecond keeps
  the list moving with RmlUi's smooth scroll.
- Dragging past either end holds the list there and re-anchors, so reversing
  scrolls back at once.
- A press on a draggable element, such as a slider handle or a scrollbar bar,
  keeps RmlUi's own drag.
- Lifting the finger clears hover, so no row stays highlighted as if a cursor
  rested on it. Focus is unchanged.
- A focused text field asks SDL for the on-screen keyboard where SDL reports one.
  Desktop text input is unchanged.

Only events SDL marks with `SDL_TOUCH_MOUSEID` take this path.

On Android the on-screen pad is a separate view above the game. While a port
menu owns input (the startup launcher, Settings or a prompt), `GameActivity`
hides the whole pad, Menu included, so every touch reaches the menu. It polls
`NativeMenu.isOpen()` every 100 ms. That reads the same published capture state as
the guest input gate (`lambo::ui::captures_input()`), so it takes no frontend lock.
Hiding releases any key the pad still held. The pad returns when the menu closes.

`lambo_frontend_touch_scroll` drives the gesture against a headless RmlUi layout:
taps, jitter, scroll distance, clamping and reversal at an end, fling and its
density scaling, horizontal motion, a sideways-only list, a draggable handle and a
list removed mid-gesture. Native CI configures with every patch and runs it.

Upstream comparison: on 2026-12-09, RecompFrontend `main` at `2ddbfc8` had no
touch handling, used the plain RmlUi SDL system interface, and pinned the same
RmlUi 6.0 commit. The change is generic but kept as a local patch; see the
[patch inventory](../patches/README.md).
`test_android_touch_controls` and `test_android_activity_lifecycle` cover the pad
rule, the key release and the poll's start and stop. No Android device, desktop
touch screen or rendered menu was touched for this change; the on-screen keyboard
and the 100 ms hand-over are **Unverified** on a device.

## The quit confirmation

Selecting Quit in the settings overlay while the game is running opens a confirmation.
Back cancels it and the game keeps running; the affirmative Quit stays on its own
confirmation. Back is the mapped menu action, not a fixed button, so the West button by
default and any remapped Back both work.

Before patch 0019 the prompt could not be dismissed with a controller at all. Upstream
builds it from plain elements that do not listen for menu actions, so a Back press never
became a menu action. A accepted because its mapping resolves to Return, which the
frontend's own element handling activates on the focused button. Patch 0019 makes the
prompt's window element answer the Back action through the same cancel path as its Cancel
button.

Back means the same thing on every prompt that uses the shared prompt, because it runs
that prompt's own cancel action. The call sites are unchanged, so this table is read from
`open_choice_prompt` and not introduced by patch 0019.

| Prompt | Confirm | Back / Cancel |
| --- | --- | --- |
| Quit confirmation | `ultramodern::quit()` | No-op. The game keeps running and you return to the settings. |
| Graphics options have unapplied changes | Saves the config, and closes if the tab was closing | Discards the unapplied graphics changes. General also stages changes behind Apply/Discard. This port does not register a Sound tab. |
| Overwrite Mods? | Installs, overwriting existing files | Aborts the installation. |
| Error Installing Mods | Hides the prompt | Hides the prompt. The install was already cancelled when this opened. |
| Unable to start with these mods | Hides the prompt | Hides the prompt. |
| Installing Mods / Please Wait | No buttons | Hides it. It closes itself once the synchronous install returns. |

Note the second row: on the graphics confirmation, Back discards unapplied changes. That
is the same action as its Discard button, but it is the one prompt where an accidental
Back press costs unsaved edits, so it is worth knowing.

Status: **Confirmed** in a played build. The quit confirmation was opened in the
running game, before and after patch 0019, with `tools/drive_input.py`:

| Step | Result |
| --- | --- |
| Unpatched build, Back on the confirmation | Prompt stays open. This is the bug. |
| Patched build, Back on the confirmation | Prompt closes, the game keeps running, the settings page that opened it is showing again. |
| Patched build, Quit on the confirmation | The game exits. |

F15 was used for the Back action. `recompui.h` maps the Back menu action to
`SDLK_F15` / `KI_F15`, and `cont_button_to_key` translates the controller's B
button to that same key, so a real F15 keypress takes the identical path. At the
time of that check, SDL keyboard input could not reach the canonical F16/F17 tab
actions because `RmlSDL::ConvertKey` stopped at `SDLK_F15`; patch 0075 now adds
those two conversions.

The prompt's window element is reached once per press, in the bubble phase, and
the walk cannot leave the prompt's document to reach the settings page, so one
Back press cannot both dismiss the prompt and navigate the page below it. Hiding
the context blurs the document, so a held button repeats into the page underneath,
where Back has no callback.

**Unverified** with a physical gamepad: the button-to-`SDLK_F15` hop was not
played, in the running game or otherwise. `lambo_frontend_settings_tests` covers
it for the default and a remapped binding, and
`tests/test_prompt_back_action.py` compiles the patch's added `PromptWindow`
against stub RmlUi types to check its Back dispatch.

The header keeps Quit and Close inside the modal at any tab count; see
[Header layout](#header-layout). The keyboard route is F1 to open the overlay,
then the Back action to focus the active tab, then Right to the last tab and one
more to leave them onto Quit.

## Options and storage

| Tab | Options | Persistence |
| --- | --- | --- |
| General | Player Name, rumble strength, slip rumble, stick deadzone, startup launcher preference, skip copyright screen, menu stick sensitivity, background input, and a hidden `debug_mode` that enables the [frontend debugger](#frontend-debugger) | Framework `general.json`, Apply/Discard; the name is also saved to `player.json`, and the launcher preference, skip copyright screen, slip rumble and menu stick sensitivity to `graphics.json` |
| Graphics | Resolution, 1/2/3/4x downsampling, aspect, HUD placement, window mode, window size, original/display/manual presentation rate, MSAA through 8x, HPFB, graphics API, texture dump path | Existing `graphics.json`, Apply/Discard |
| Enhancements | Cars per race, automatic pit stops, camera distance/height/FOV, track detail, draw distance, fog, car select details, HUD bar removal, split-screen fog and sky | Existing `graphics.json`, immediate |
| Controls | N64 button/stick remapping, keyboard/controller profiles, 1-4 player assignment | Framework `controls-framework.json` |
| Driving | Analog/digital throttle and brake (source axis/direction, deadzone, saturation) plus default-off Android gyro steering, steering range/deadzone/inversion, auto-accelerate, and [force feedback](force-feedback.md) | Framework `driving-controls.json`, Apply/Discard |
| Cheats | Session-only cheat toggles; see [Cheats](cheats.md) | Not saved; reset on each launch |
| Mods | Package installation, enable/disable, ordering, per-mod settings, and texture packs | Runtime `mods.json` and `mod_config/` |
| Debug | Pre-alpha ray-traced shadows (off by default) with shadow quality and softness, and the developer overlay | Existing `graphics.json`, immediate save, restart for the overlay |

Options are grouped by `config::set_tab_layout` (patch 0076). Common options are visible; the
rest sit in a section that starts closed. An option that only refines another one is hidden
until that choice is on: analog pedal tuning, steering smoothing rates, gyro tuning, shadow
quality, and draw distance under Track detail. Gyro rows are shown only on Android. A new
option needs a description and a place in its tab's layout; `lambo_frontend_settings` checks both.

Refreshing a page from the port never writes a setting back, so opening the menu cannot save a
launch-time environment override.

The graphics API, the Debug tab's developer overlay and the texture dump path require
restart. Window size is not one of them: applying a size resizes the window
straight away, and a size picked in fullscreen is used when you leave
fullscreen.
Texture packs are not a Graphics option: the Mods tab installs, enables, disables, and
orders them. The legacy `texture_pack` key still loads ahead of Mods packs and survives a
Graphics save; it is not editable from the UI. Unsupported
MSAA options are disabled using the port renderer's actual device capabilities. Downsampling
only affects Original/Original2x resolution, matching the renderer. Game simulation remains
at its original rate independently of the presentation setting.

The Graphics window size is picked from common desktop resolutions (16:9, 16:10 and 4:3
presets) plus Custom. A pick only stages the choice behind Apply/Discard and resolves into the
existing `window_width`/`window_height` keys, so the persisted format is unchanged. Applying
resizes the window without a restart; `src/lambo_window_resize.h` owns the rule the main-thread
pump uses.

The size is compared with the last size applied, never with the live window, so a window you
dragged by hand keeps the size you dragged and no frame resizes pointlessly. Window mode and
size are planned together from one read of the window and applied mode-first, because one
Apply can change both: a size planned against the window as it is now, rather than as it will
be, would be consumed by a window that had just gone fullscreen, where SDL ignores it, and
would never be applied at all. A request that meets a fullscreen, minimized or maximized window
waits instead of being dropped, so a size picked in fullscreen is used when you leave
fullscreen. A size set
by hand in `graphics.json` shows as Custom and is preserved unless a preset is picked; Custom
is disabled while a preset is current, because choosing it would be a no-op.
Long enum selections wrap within the options column through patch 0020; the
window-size presets previously overlapped in a single row.
This was checked in a native Windows build at 1600x900: all twelve choices fit
in two rows, and selecting 1920x1200 from the second row then applying saved
that size in `graphics.json`. Other platforms remain unverified.

Graphics/enhancement persistence stays in the existing port implementation so unknown keys,
per-circuit numeric overrides, portable paths and environment overrides are preserved. The
framework's Config schema has a small downstream external-storage hook; there is no second
graphics/enhancements JSON writer. A fullscreen change made outside the overlay (F11 /
Alt+Enter) and the guest Championship name editor are synchronized back into the shared
settings. An unrelated Apply does not undo a concurrent fullscreen change.

The player name and startup launcher preference moved from the old Driver page onto General,
which is the page the framework offers them. General therefore carries the same Apply/Discard
footer the Driver page had, and rumble strength, stick deadzone and background input are staged
behind that footer too. The name is a staged text edit: `player.json` is written when Apply
publishes the field rather than on every keystroke, so a half-typed name never reaches a saved
record. A pending name edit is judged on its own, so an unrelated pending slider does not stop a
Championship name save from appearing in the field. General is not external-storage: because the
framework owns `general.json` and serialises every option on the page, that file also carries a
copy of the port's values. `player.json` and `graphics.json` remain the port's authoritative copies.

Legacy `controls.json` is left untouched. On first launch its custom controller mappings are
imported as selectable `Imported ...` profiles. Startup matches the actual connected device's
SDL GUID to its imported profile when there is no existing framework association. Previously
saved framework profile choices take precedence; they can be changed in Controls. Framework
identity hashes are reconstructed on load so those choices survive restarting the game.
The framework supports two bindings per input
and uses its shared stick deadzone/digital-axis threshold; extra legacy bindings and per-axis
threshold/deadzone calibration remain recoverable in the original file, but are not imported.
Review calibration in General after selecting an imported profile.

The Driving tab holds pedal calibration alongside the gyro/auto-accelerate assists; the
former separate Pedals tab and its `pedals.json` are gone. Pedal defaults are imported from
the legacy preferred controller profile, or from an existing `pedals.json` that fills any
pedal value the merged page has not stored yet. Pedal calibration applies to the controller
assigned to player one, consistent with the existing player-one analog race hooks. N64 digital
bindings remain available in menus. This does not add new analog gameplay mechanics to
players 2-4.

The subsequent [mod integration](modding.md) enables the shared mod loader and Mods tab.
The existing launcher/ROM selection policy and audio sink are retained.

## Building and checking

RecompFrontend is pinned at `b1a1477c6556aeb7ed45defbfb5924f721efebc1` and
N64ModernRuntime at `cdf5abbd5026fef5c364c676e4667c45e42b6863`. RmlUi is now the frontend's
nested dependency, not a second direct submodule. Use recursive submodule initialization
and the normal build scripts. CMake applies the frontend patches, including
0031 and 0032, idempotently and refuses
conflicting dependency edits. Existing scheduler/audio/VI and lazy-RDRAM patches still apply;
the newer runtime already includes the former dummy-VI control-register fix. Patch 0018
restores the first-game-display-list call to the port renderer's `enable_instant_present()`.
Launcher dummy workloads keep their existing presentation behavior; gameplay uses RT64's
`PresentEarly` mode, as before the migration. Removing this transition made RT64 detect
60 Hz instead of this game's 30 Hz workload rate: a 120 Hz display then received only two
interpolated frames per workload instead of four. The fix retains display-rate interpolation
and both current library pins.

`lambo_frontend_settings_tests` checks legacy graphics/unknown-key preservation, option
coverage, the window-size picker (every preset resolving to the size it names, discard, and
Custom preservation), the absence of a Graphics texture-pack control, `texture_pack` survival across a
graphics save and the explicit clear that migrates a pack to Mods, Apply/Discard,
cross-surface fullscreen updates, legacy profile conversion,
pre-attached SDL controllers without added events, preferred-device selection, imported
device mappings, profile save/reload, duplicate added events, four SDL virtual controllers,
reassignment, cross-player isolation and menu-action resolution for unassigned and
unresolved controllers, including the default and a remapped Back binding. It seeds and
clears its own config files, including the `.bak` copies the loader falls back to, so it
stays repeatable in a reused CTest directory. The
controller-Pak test also verifies all four players' buttons
and signed stick bytes through the actual guest Joybus bridge. The normal
`tools/run_game_scenario.py scenarios/harness-smoke.json` checks the game/replay path.
Native Windows overlay and race smoke checks were run for this migration. Linux, macOS,
Android and physical-controller/haptic validation still need platform/device testing.

`python tools/run_game_scenario.py scenarios/frontend-rt64-smoke.json` runs the native RT64
race and requires `PresentEarly` on the first game display list. The before/after replay
confirmed 30 Hz detection and four interpolated frames at 120 Hz after the repair. This
checks the presentation contract, not subjective motion quality. Controller auto-selection
is a startup policy; hotplug reassignment remains available through Controls > Assign players.

The original standalone exploration remains under `experiments/recompfrontend`; it is not
the game's build or runtime path.

## Settings refresh lifetime

The presentation thread refreshes settings on queued page opens and menu-opening
input. While a context captures input, an unchanged settings revision skips the
schema walk. Config setters and `load_and_apply_graphics`, cheat changes, and
successful saved-name updates/explicit reloads publish a revision after changing their values.
The revision is a notification; each value retains its existing owning lock or
atomic. A publisher added to these sources must also notify the revision.

General and Graphics confirmation edits keep refreshing under their existing
per-option rules. The first refresh after Apply or Discard also runs, even if
no publisher changed a value: an external update may have been deferred while
the option held an edit. Page opens always force a refresh. There is no
external file watcher; graphics reloads use `load_and_apply_graphics`.

Replay's unconfigured input path and per-VI exit query use atomic notifications.
Configured playback/recording still take the replay state mutex to stage and
verify each frame. Harness probes are owned by the VI thread and publish
independent relaxed atomic fields. A diagnostic reader can see adjacent VIs in
one snapshot; the fields are never used to drive gameplay or replay ordering.
