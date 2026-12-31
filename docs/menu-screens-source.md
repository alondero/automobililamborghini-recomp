# USA menu screens source replacement

Status: **Implemented**. [guest/menu_screens.c](../guest/menu_screens.c)
replaces the complete function `func_80038D6C`, runtime
`0x8003816C..0x8003C184`, body SHA-256
`483b7e69c225e65fbd740a148931bb46701a9b4f20d9bfbe0bf2bfd589ab3135`.
The shared oracle method, game runs, limits and record layouts are in
[race core source](race-core-source.md).

## What it does

The state dispatcher calls it once a frame on the game thread, from five menu and
results states. It has no arguments. It advances the menu fades, then draws the
screen whose number is at `0x80098560`.

| Screen | Content |
|---|---|
| 1, 2, 4 to 6, 8 | Logo and item list |
| 3, 9, 12 | Circuit choice |
| 7 | Records, 30 pages |
| 10 | Championship |
| 11 | All circuits |
| 13 to 17 | Car choice |
| 18 to 20, 30, 31 | Save device, drawn by `func_8004DDE8` |
| 21 to 24 | Name entry |
| 25, 26 | Results and standings |
| 27 | Statistics |
| 28 | Split-screen results |
| 29 | Victory |
| 32 to 37 | The port's [option screens](native-options-menu.md) |
| Any other | Title. Its timer starts the demo. |

[guest/menu_items.c](../guest/menu_items.c) draws the items of each screen and
runs menu input.

## Port behavior

Option screens and larger fields used to be generated hooks inside this function:

- **Option screens.** The source calls `native_options_frame()` before the
  original switch and returns if it drew a screen.
- **Showroom.** When the [showroom](showroom.md) is on, screens 13 to 17 set up the chosen
  car as before, and `draw_showroom()` then draws it in place of the menu's picture.
- **Larger fields.** With more than six cars the results and standings tables
  use smaller row steps. With more than eight they use two columns of eight and
  names of at most seven letters. Places past sixth earn no points.

Fields of up to six cars keep the original table. `showroom_open()` asks the host; the rest makes no host call.

## Unreachable outcomes

At `0x80038F34` and `0x80038F40` the car screen tests that its number is 13 to
17, which the switch already ensures. At `0x8003B08C` and `0x8003B448` a table
row tests for an empty field.

## Verification

The parity test keeps the former host functions for larger fields as a frozen
reference. It also checks that every text of a 16-car table stays inside the
panel.
~~~text
cmake --build build --target lambo_menu_screens_parity_tests
ctest --test-dir build -R lambo_menu_screens_parity --output-on-failure
python -m unittest tests.test_race_core_evidence
~~~
