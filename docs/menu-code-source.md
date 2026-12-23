# Recovered menu code

Status: **behavioral source**. The game links this source instead of the recompiled original.
The button handlers, text, pictures and panels of the menus. [Menu screens](menu-screens-source.md) covers the body that draws them.

## Proof

`tests/test_<unit>_parity.cpp` runs each compiled function and its ROM original on the same memory. It compares every
ordered service call, all RAM outside the stack, and the result. Both outcomes of every original branch must occur, except those
listed here as impossible. [The race core page](race-core-source.md) describes the method and its limits. The comparison is not a
driving test. `tests/recovered_bodies.json` records the measured boundaries, and `tests/test_recovered_evidence.py` measures them again.

## USA title screens and screen changes

Source: `guest/title_screens.c`. Twelve functions run on the game thread. The game
state machine calls the setup and update pairs; the menu code calls the others.

### What it does

- `func_80038520` and `func_80038598`: the first screen. It shows the logo and up to
  four Controller Pak notices, at y 110, 122, 134 and 146. It stays 180 updates.
- `func_80038794` and `func_80038818`: the license screen. It stays 200 updates.
- Both screens start to fade out when 50 updates are left. The next state starts when
  the count is 0 and the fade level is 0.
- `func_80038BD8`: opens the menus. With `0x800A3A58` set it calls `func_80050274` first.
  A menu screen may be waiting after that. If none is, and the state is still 5, the
  state becomes 6.
- `func_80038C88`, `func_80038CD4`, `func_80038D20`: open menu screens 25 (race results),
  27 (statistics) and 28 (split-screen results).
- `func_800383A8`: changes the menu screen. It remembers the open screen unless the
  table at `0x80089A94` holds 0 for it or it is already on top. A negative number leaves
  the menus with a fade.
- `func_80038498`: sets the video mode from the console type at `0x80000300`. Type 1
  uses `0x8008C540`, type 2 uses `0x8008CE00`. Any other type blanks the picture instead.
- `func_80038110`: starts the display list of a flat screen.
- `func_800454DC`: draws a picture of 16-bit pixels in pieces. An alpha below 256 blends it.

### Data

| Address | Meaning |
|---|---|
| `0x800985AC` | Updates a title screen still stays |
| `0x800986B0` | Four notice numbers, or -1. They index the text table at `0x801E9EB0` |
| `0x80098560`, `0x80098562` | Open menu screen, next menu screen |
| `0x80098564`, `0x80098568` | Depth and entries of the way back |
| `0x800A2D04`, `0x800A2D06`, `0x800A2D08` | Fade step, delay and level |
| ROM `0x149610`, `0xFB70` bytes | Menu data, loaded to `0x801E9EB0` |

### Original behavior kept on purpose

`func_800454DC` sets the height of the last row of pieces to the part that does **not**
fit, not to the part that is left. Every caller found uses a height that is a whole
number of pieces, so it does not show. This is probably a bug.

### Limits

Every branch outcome is reached. The meaning of `0x800985AE` is unknown. The way the
fade delay counts is in the state machine, not here.

## Menu buttons

`guest/menu_buttons.c` holds the 52 handlers of the menu buttons, runtime `0x8003DA80` to `0x8003F4EC` and `0x800408C0` to `0x80041014`. They run on the game thread.

- The menu item records in ROM `0x149AF0` to `0x14AA50` hold their addresses, and the menu input body calls the handler of the item under the cursor. A few handlers also have direct callers.
- Most handlers change one setting or open a screen by number with `func_800383A8`.
- Rounds of the edited championship count from 1. The editor allows 3 to 12 rounds, and its buttons fade when a limit is reached. The default is six rounds of six laps.
- A record page flashes the row that was just filed for 180 updates.
- When the first player's time trial makes the page, the second player's time is not filed. This is what the original does.
- `func_8003E704`, the two players button, was missing from the generated function table before this source existed. The ROM reaches it only through a menu item, so the port had no body to call. The port then stopped with "Failed to find function at 0x8003DB04" when a player chose two players. With this source the button leads to a two-player race.

Every branch outcome is reached.

## USA race times and records

Source: `guest/record_times.c`. Six functions run on the game thread.

### What it does

- `func_8005482C`: a player's race time is the sum of the laps. Ten hours or more
  stores -1 in all four fields.
- `func_80054BCC`: a player's championship time is the sum of rounds 1 to the current
  one. A round with negative minutes, or a sum of an hour, stores -1.
- `func_8005464C`: writes a time as `MM'SS"TT`. TT are sixtieths of a second, not
  hundredths. Minutes outside 0 to 59, or a negative part, give dashes.
- `func_80040868`: enters a time in the best five. It returns the place from 0, or -1.
- `func_80041C14`: draws a player's name and how often they took places 1 to 4.
- `func_80041E04`: draws the victory code.

### Best-five tables

Six tables of `0x6E` bytes start at `0x800A4382`: five times, then five names of 14
bytes. They come in pairs, one for each difficulty. The first pair is for circuits 0 to
4, the second for circuit 5, the third for championships (`guest/best_races.c`).
An equal time goes behind the older one.

### Victory code

The code mixes minutes, seconds and sixtieths (M, S, T), six bits of each:

- `a = 63 - M`, `b = S xor 63`, `c` = T with its two octal digits swapped.
- `n(d)` is how often the decimal digit d occurs in the two digits of a, b and c.
- `ones` is the number of set bits in a, b and c.

| Number | Value |
|---|---|
| 1 | `4 * (a or b or c) + a + b + c` |
| 2 | `64 n(4) + 8 n(9) + n(2) + c + 143` |
| 3 | `64 n(3) + 8 n(1) + n(8) + b + 217` |
| 4 | `64 n(6) + 8 n(7) + n(0) + a + 7 ones + 179` |

The test covers every value of a minute, second and sixtieth, but not every combination.

### Unreachable outcome

`0x800542DC` not taken: `func_80054BCC` checks a round's minutes for a negative value a
second time. Nothing between the checks writes them, because a championship has at most
twelve rounds and the sum lies behind them.

### Original behavior kept on purpose

- Each field carries at most one, so a stored part of 120 or more stays too large.
- `func_80040868` copies the player's name as it is in memory. It does not restore the
  saved name first, as the lap record and championship tables do in this port
  (`docs/player-names.md`). Whether a player can see an old name there is not verified.

The low halves of the arguments count; the test passes noise in the high halves.

## USA menu panel source replacement

[guest/menu_panel.c](../guest/menu_panel.c) replaces seven functions, runtime
`0x80047AD8..0x8004B470`. They draw the menu panel,
the areas inside it, and the plates of the item list.

| Function | Draws |
|---|---|
| `func_800486D8` | Panel fill, 4-pixel border and title. Also moves the panel. |
| `func_80049024` | Plain area with an 8-pixel border |
| `func_80049894` | Border of a sunken area or model window |
| `func_8004A25C` | Button plate and its word |
| `func_8004A9B8` | Ring of the name entry cursor |
| `func_8004AC90` | Value plate: one of three words, or the text buffer |
| `func_8004AFD8` | Arrow plate and arrow: up, down, left, right |

### Facts

- The four drawn edges at `0x800985A4` move toward the targets at `0x8009859C`,
  at most 8 pixels a frame each. While an edge moves, the menu opacity at
  `0x80098590` stays 0. The last step stays in the scratch halfword `0x80098830`.
- The title appears once the left and right edges are in place. Its address comes
  from the table at `0x801EA0D0`, by screen number.
- `func_800486D8` returns 1 when all edges are in place and the screen is the next
  screen, else 0. It then starts the blinking ring if its step is 0.
- An area takes the distance of each edge from the same panel edge. It draws
  nothing if it is under 16 pixels wide or high.
- A button looks pressed when it is the selected item, A or START is held on the
  menu's port, and the opacity is at least 200. Its word or arrow then moves one
  pixel right and down.
- An item with a negative availability uses half the opacity.
- Plates are drawn in two parts from both ends of a wider picture, so one picture
  serves every width.

### Original behavior kept

- A dimmed item halves the shared opacity and doubles it afterward. An odd opacity
  therefore loses 1.
- The last border strip of the panel ends 2 pixels above its corner. The strip of a
  plain area ends 7 above. The bottom strip covers that gap.
- Halfword arguments and sums wrap at 16 bits.

### Verification

The parity test compares all display list words, RAM, service calls, and the result
of `func_800486D8`. Both outcomes of every branch are covered. None is listed as
unreachable. Text drawing uses stand-ins. This is not a visual check.

### Unknown

The value plate draws no word for values other than -1 to 2. Whether an item uses
that is not known.

## USA menu font source replacement

[guest/menu_fonts.c](../guest/menu_fonts.c) replaces four functions, runtime
`0x8004C0B4..0x8004D0B8`. Menus, the race HUD and results use them.

| Function | Does |
|---|---|
| `func_8004CCB4` | Chrome font, 16 by 16 color pictures |
| `func_8004D468` | Small font, 10 by 8. The caller loads its picture. |
| `func_8004D734` | Plate font, 8 by 8, brighter to the right |
| `func_8004DB08` | Writes a number into the text buffer `0x801797E0` |

### Data

| Address | Content |
|---|---|
| `0x8016F5D0` | Characters of the line, 64 halfwords |
| `0x8016F650` | Left edges in the chrome font; picture numbers in the others |
| `0x8015DA16`, `0x8015DA8A` | Chrome picture and width by character |
| `0x8013F820` | Chrome pictures, `0x400` bytes each |
| `0x8015DB66`, `0x8015DB40` | Small picture by character and width by picture |
| `0x801E9F38` | Plate font widths, from the space on |
| `0x80089B0C` | Powers of ten |

### Facts

- The chrome font loads each picture once and draws it at every place that uses it.
  A used place becomes a space in the character array. A character whose table entry
  is a space is not drawn, but its width still counts.
- The small font shows a space for a character it does not have.
- The plate font starts at brightness 160 and adds 96 over the line, divided by its
  length. Its opacity is the menu opacity at `0x80098590`.
- Loop counters and widths in `0x800986D8`, `0x800986E8`, `0x80098730`, `0x8009870A`
  and `0x80098840` keep their last values, as in the original.

### Original behavior kept

- An empty string in the plate font divides by zero.
- The power of ten for a sixth digit is 100000, which does not fit a halfword and
  reads as -31072. Six or seven digits give wrong text. With eight, a number that is
  not negative never ends, because the table entry is 0. The recovered callers ask
  for one to five digits.
- The first digit counts past `9` when a number needs more digits.
- No function checks the length of a string. More than 63 characters run from one
  line array into the next. The test does not cover that.

### Unreachable outcomes

All are in `func_8004D734`.

| Outcome | Reason |
|---|---|
| `0x8004CB74` taken, `0x8004CC68` not taken | An empty string. The division stops the original. |
| `0x8004CCCC` taken | An empty string, or a first character of 287, which a byte cannot hold |
| `0x8004CC78` not taken, `0x8004CC80` both | The compiler's division check for a length of -1 |

### Verification

The parity test compares all display list words and RAM for random strings of 0 to 63
characters, positions off the screen, and numbers in the full halfword range. It does
not run the case that never ends. This is not a visual check.

## USA Controller Pak screen source replacement

[guest/pak_screens.c](../guest/pak_screens.c) replaces two functions.
`func_8004DCC0`, runtime `0x8004D0C0..0x8004D1E8`, loads the menu data and opens the
first pak screen. `func_8004DDE8`, runtime `0x8004D1E8..0x8004E098`, draws one frame
of screens 18 to 20, 30 and 31.

### Setup

It opens screen 18 when there is no message at `0x800985F4`, else screen 20. It loads
the menu data from ROM `0x149610`, `0xFB70` bytes, but not the scene.

### Screens

The panel and its items are drawn first. The text follows once the menu opacity is
over 200 and the panel shows its final screen.

| State | Text |
|---|---|
| No question, no message, pak ready | Up to 7 of 16 notes from the selected one, their pages, and the free pages |
| No question, no message, no pak | No pak, or damaged pak for state -2 |
| Question 1 | Delete this note? |
| Question 2 | Repair the pak? |
| Question 4, 5, 6 | Create a file, load records, save records |
| Any other question value | The message at `0x800985F4`, with a second or third line for 2, 19, 21, 25 and 31 |

A message value is an index into the 34 texts at `0x801E9EB0`.

### Data

| Address | Content |
|---|---|
| `0x800985F0` | Selected note |
| `0x800985F2`, `0x800985F4` | Question and message |
| `0x80110F48` | Port of the pak, negative for none |
| `0x80111048`, `0x8011104C` | Count of notes, free bytes |
| `0x80111850` | Notes, `0x38` bytes each: name, extension at `0x11`, size at `0x2C` |
| `0x800A3A2C` | Pak state, 0 when ready |
| `0x801EA1C2` | Availability of the REMOVE button. It is 0 only when a used note is selected. |

The other bytes of a note are unknown.

### Verification

The parity test compares all display list words, RAM and ordered calls. Both outcomes
of every branch are covered. None is listed as unreachable. Drawing and text use
stand-ins. The item stand-in sometimes moves the list or opens another screen, as a
button press does. This is not a visual check, and no real pak was used.
