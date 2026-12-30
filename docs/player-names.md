# Persisted player names and records

This note records a historical player-name persistence bug: a saved name was not
restored to the ROM's source
buffer before a record writer runs. Loading also normalizes ASCII lowercase in
`player.json` to the ROM keyboard's uppercase alphabet as defensive input handling.
The two writers in the table below now restore the saved identity without requiring a visit to the editor.

Status: implemented source notes with historical measurements. No checked-in
round-trip regression test covers the record path described below.

## Settings validation

The Player Name setting in General checks the typed name before Apply. Use 1 to
12 letters or spaces. Lowercase is uppercased, extra surrounding or repeated
whitespace is normalized, and numbers, accents and symbols are rejected. An
invalid typed name stays in the field with an explanation, and Apply stays
unavailable until it is corrected. The untouched empty factory state does not
block other General settings, but clearing an existing name is invalid.

When a controller presses Accept on the field, an on-screen keyboard opens
(`src/ui/lambo_name_keyboard.cpp`, patch 0098). A PS5 has no other way to type
there. Its Done button fills the field; Apply still saves it.

A successful Apply shows the normalized name. If the save file cannot be
written, the typed name also stays in place and the error says to check storage
permissions before choosing Apply again.

The records header at `0x800A4160` is not the player's name. Do not overwrite it or
pre-populate leaderboard rows. The ROM record writers copy from
`0x800A4160 + 0x6C6 + player_index * 13`, with zero-based player indices. Player
one's source is `0x800A4826`, the same buffer used by the name editor (whose driver
selector at `0x800CE6A6` is instead one-based).

| Writer | Runtime entry / generated symbol | Restoration boundary |
| --- | --- | --- |
| Lap completion | `0x80029628` / `func_8002A228` | `time_lap()` in `guest/lap_times.c`, after eligibility and player ownership have been resolved |
| Five-entry leaderboard | `0x8003F5F0` / `func_800401F0` | Entry of `guest/best_races.c`, with the signed zero-based player index |

A third writer, `func_80040868` in `guest/record_times.c`, stores the five best single
race and time trial times. It copies the name without restoring it first, as the
original does. Whether a player can see a stale name there is not verified.

Lap completion has four name destinations relative to the records base: `0x72`
(race), `0x17A` (mirrored race), `0x516` (Time Trial), and `0x61E` (mirrored Time
Trial), plus the ROM's class/track offsets. The leaderboard has normal (`0x402`)
and mirrored (`0x470`) tables. Each table row is 14 bytes; the ROM copies the
13-byte name and preserves its own ranking and row-shifting behavior.

`lambo_player_records_tests` runs both guest functions with the production host
seams. It exercises no-edit persisted names,
both modes/directions, guest ownership, record shifting, confirmed edits and name
validation:

```sh
cmake --build build --target lambo_player_records_tests
ctest --test-dir build -R '^lambo_player_records$' --output-on-failure
```

`lambo_name_restore()` restores only player one's source buffer before the
ranking and insertion logic runs; guest source ranges are left untouched.

This deterministic test verifies the record-writing code, not driving, rendering,
Controller Pak serialization, or complete gameplay traversal.
