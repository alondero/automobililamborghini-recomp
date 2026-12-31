# Native option screens

Status: **Experimental**. The menu item renderer is reconstructed in guest C and
has ROM-oracle parity coverage. The OPTIONS pages (screens 32 to 36) were
checked in the running game on Linux with a software Vulkan driver at 4:3 and
16:9. The Arcade series and ARCADE SETUP screens (11 and 37) were checked on
Windows with RT64 at 1600x900. Android and physical controllers are
**Unverified**. So is entering fullscreen from the DISPLAY screen: the test
display had no window manager. Window size and resolution changes were seen to
apply at once.

## For players

Choose **OPTIONS** on the START screen. GAME, CONTROLLERS and SOUND are the
original screens. The others hold the port's main settings:

| Screen | Settings |
| --- | --- |
| DISPLAY | Window mode, window size, aspect ratio, HUD position, HDR |
| GRAPHICS | Resolution, supersampling, anti-aliasing, frame rate, frame limit |
| SCENERY | Track detail, draw distance, fog, fog and sky for 3-4 players |
| VIEW | Camera distance, camera height, wide angle, car details, blue HUD bar |
| GAMEPLAY | Cars per race, automatic pit stops, slip rumble, menu stick, tyre condition display |

The original Arcade series screen (11) keeps its circuit maps, panel, BASIC
SERIES button and PRO SERIES button. Choosing a series opens the ARCADE SETUP
screen for it:

| Row | Choices |
| --- | --- |
| SERIES | BASIC SERIES, PRO SERIES |
| DIFFICULTY | NOVICE, EXPERT |
| TIME BONUS | ORIGINAL, +2 SEC, +4 SEC |
| WEATHER | ORIGINAL, SUNSET, NIGHT, WET, WET NIGHT, CHANGING |
| START RACE | begins the race |

START RACE is selected when the screen opens. Up and down move between rows.
Press A to choose a row or advance it. Left and right also step a choice. SERIES
shows the current Arcade circuit. DIFFICULTY is the game's setting from the GAME
screen. TIME BONUS is the saved `arcade_time_bonus` setting also shown in
Enhancements: ORIGINAL is the original game, +2 SEC adds two seconds at every
Arcade checkpoint, and +4 SEC adds four. WEATHER is the saved `weather` setting,
also shown in Enhancements; it applies to every race. See [weather](weather.md). Press B to return to the Arcade series
screen. Pressing B on car selection returns to ARCADE SETUP, so you can change
the setup before choosing a car.

- Press A to pick the next choice. Left and right also step through choices.
- For a number, select an arrow and press A.
- Press B or choose DONE to go back.
- Changes apply and save straight away.
- A grey row cannot be changed now. Supersampling needs a resolution other than
  AUTO. Frame limit needs the MANUAL frame rate. Draw distance needs a track
  detail other than ORIGINAL.
- Window size skips sizes larger than the display.
- CUSTOM means the value was edited by hand. Stepping away picks a named value.

The F1 settings menu shows the same values and has everything else, such as
controls, mods and cheats.

## Evidence for the ROM's menu

All addresses are USA runtime addresses. The ROM offset is the address minus
`0x80000000` plus `0xC00` for code, and minus `0x800A08A0` for menu assets
(ROM `0x149610` loads at `0x801E9EB0`).

| Item | Address | Contents |
| --- | --- | --- |
| Word pointers | `0x801E9FB0` | 109 string pointers. Buttons and values name words by index. Screen titles are words 72 + screen. Word 72 is empty and no item uses it; port screen 37 borrows it. |
| Item lists | `0x801EB320` | One list pointer per screen id, 1 to 31. |
| Glyph advances | `0x801E9F38` | s16 per character, from space to `[`. |
| Menu state | `0x80098560` | See [menu input](menu-input.md). |

`func_80042270` (runtime `0x80041670..0x80041BD4`, ROM `0x42270..0x427D4`, 345
instructions) draws a screen. It walks the list of 32-byte item records until a
negative kind. The layout is `MenuItem` in
[menu_input.h](../guest/menu_input.h):

| Offset | Field |
| --- | --- |
| +0 | kind: 0 text, 1 wide button, 2-5 up/down/left/right arrow, 6 small button |
| +2 | availability: negative is greyed and skipped; otherwise the walk writes the item's index |
| +4 | function called by A or Start |
| +8 | pointer to an s16 value |
| +0xC, +0xE | position from the panel's centre line and top edge |
| +0x10 | neighbour indices: up, down, left, right |
| +0x18 | label word. For text, nonzero means "print the value as a number" |
| +0x1A | three choice words, indexed by the value |

Menu input runs inside the walk, at the selected item and before it is drawn.

## Source replacement

[guest/menu_items.c](../guest/menu_items.c) replaces the whole function and
keeps its entry address. It uses the same pipeline as the other
[guest sources](automatic-pit-stops.md). It is recovered behaviour, not matching
source. The panel, plate, arrow and font routines it calls are still ROM code.

`lambo_menu_items_parity` runs the recompiled ROM body and the guest source over
3,840 frames: every ROM screen except OPTIONS, with selections, greyed items,
values, panel sizes, name entry, and input that moves the selection or changes
the screen mid-walk. Call order, arguments, call-time state and all other RAM
must agree. Only the compiler's stack and the patch image are excluded.

## Port screens

[guest/native_options.c](../guest/native_options.c) fills in the same item
records and calls the same ROM routines, so the artwork, text, sounds,
highlight and panel animation are the game's own.

- OPTIONS (screen 4) gets a longer item list in the START screen's two-column
  grid. Its ROM drawing case is unchanged. The Arcade series screen (11) uses a
  port-owned item list with only its two series buttons, at the ROM's positions
  and links. Its drawing case, circuit maps and panel are the ROM's. Each button
  opens ARCADE SETUP.
- ARCADE SETUP (screen 37) uses a port-owned item list in the option-page
  layout. SERIES reads `race_circuit` (0 basic, 3 pro) and sets it. DIFFICULTY
  binds `chosen_difficulty` and uses the ROM's `toggle_setting_button`
  (`0x8003DA98`). TIME BONUS uses the host option. START RACE sets `viewport` to 1
  and opens screen 13 or 14, as the ROM's `start_car_selection` does. Leaving
  ARCADE SETUP for car selection pushes screen 37 onto the history stack, so B
  on car selection returns here; another B returns to the Arcade series screen.
  The ROM's per-screen Back table ends at screen 31, so
  [guest/title_screens.c](../guest/title_screens.c) treats port screens as
  returnable instead of indexing past `menu_can_return`.
- The new option screens use ids 32 to 37. The original dispatcher
  `func_80038D6C` has no case for them. Its source,
  [guest/menu_screens.c](../guest/menu_screens.c), calls `native_options_frame()`
  before the switch and returns when that drew a screen.
- Opening a screen and DONE use the ROM's own functions, `func_800383A8` and
  `0x8003EACC`, so history works as it does elsewhere. The ROM's per-screen
  Back table has no entry past its last screen, so
  [guest/menu_input.c](../guest/menu_input.c) enables Back for the port's ids.
- Port text is not in the word table. The empty word 72, or the screen's title
  word, points at port text during one draw call and is then restored. The ROM's
  title words end at 72 + 36, so screen 37 borrows word 72 for its title as well;
  [guest/menu_panel.c](../guest/menu_panel.c) uses the same lookup.
- Text must fit the ROM's 96-pixel plates. The parity test measures every string
  with the ROM's own glyph advances.
- Panels with five rows reach the logo, so they leave it out. The ROM's CIRCUIT,
  CAR and CHAMPIONSHIP screens do the same.

Guest patch memory is not in a save state. The item records are rebuilt before
each use and hold no state.

## Host interface

[option_ids.h](../guest/option_ids.h) names the options for both sides.
[lambo_native_options.cpp](../src/lambo_native_options.cpp) answers three calls
on the game thread. No guest pointer crosses them.

| Call | Arguments | Result |
| --- | --- | --- |
| `lambo_option_value` | a0 option | s32 choice index or number |
| `lambo_option_available` | a0 option | 1 when the row can change |
| `lambo_option_step` | a0 option, a1 -1 or 1 | none; saves and applies |

`lambo_config` still owns every value and its range. A step takes the frontend
lock, as the F1 menu does, so two edits cannot lose each other. An open F1 page
reads the new value through the settings revision. An unknown or unavailable
option is ignored. Named window sizes, track detail levels and draw distances
come from [lambo_setting_choices.h](../src/lambo_setting_choices.h), which the F1
menu also uses.

To add a row, append an id, answer it in the three host functions, and add the
row to a page. A page holds five rows.

## Checks

~~~text
ctest --test-dir build -R "lambo_(menu_items_parity|menu_setup_parity|menu_input_parity|menu_screens_parity|native_options)"
python tools/show_feature.py options-menu
~~~

The `lambo_menu_items_parity` test also checks the Arcade series and ARCADE
SETUP item lists, labels, panel, links and row steps. The title-screen parity
test checks that leaving ARCADE SETUP pushes it onto the history stack without
reading past the ROM Back table, and the menu-input parity test checks that B on
car selection returns to ARCADE SETUP. The scenario opens the
OPTIONS pages (screens 32 to 36) from a replay, changes settings and checks the
logged results. It fails if a screen was never drawn, and saves one frame of
each as `evidence.png` for review. On Linux the frames come from
RT64 on a software Vulkan driver. Nothing checks their text or layout
automatically, so [look at them](testing.md#feature-evidence).

The Japanese ROM and the Miyoo build keep their original menus.
