# Names in guest source

You should be able to change a system in `guest/` without looking up an address,
an offset or a function number. This page has the rules that keep it so, says where
to find each name, and lists what has no name and why.

[tests/test_guest_readability.py](../tests/test_guest_readability.py) checks the
rules and the list of exceptions without a ROM.

## Where to look

| You want | Look in |
| --- | --- |
| The function that does something | [function_names.h](../guest/function_names.h), grouped by source file |
| A game state, mode, race phase, button, object flag or channel number | [game_constants.h](../guest/game_constants.h) |
| A car, racer, engine, part or controller | [race_records.h](../guest/race_records.h) |
| The track, car shapes, lights, race times | [race_world.h](../guest/race_world.h) |
| A value that more than one source uses | [guest_globals.h](../guest/guest_globals.h) |
| Car physics | [vehicle_physics.h](../guest/vehicle_physics.h) and [vehicle_update.h](../guest/vehicle_update.h) |
| Pit stops, the pit crew and its models | [pit_state.h](../guest/pit_state.h) |
| Menu screens and the items on each | [menu_input.h](../guest/menu_input.h) |
| Words that the game writes on the screen | [race_text.h](../guest/race_text.h), [pak_state.h](../guest/pak_state.h) |
| A display-list command or a shared list | [display_commands.h](../guest/display_commands.h) |
| Matrices and lists of one frame | [task_slot.h](../guest/task_slot.h) |
| Threads and their messages | [message_queues.h](../guest/message_queues.h) |
| Sound effects, songs and the mixer | [sound_bank.h](../guest/sound_bank.h), [mixer.h](../guest/mixer.h) |
| The address of a function | `lamborghini.syms.toml`, by the symbol in `function_names.h` |

## Rules

1. **Call a function by its name.** The symbol `func_XXXXXXXX` stays the function's
   identity for the recompiler, mods, the host and the tests. It appears only in
   `function_names.h`, `empty_functions.c`, and the exports of the assembly sources.
2. **Write an address once, in a `#define` that names it.** If two sources need it,
   move the name to a shared header.
3. **Read a record by field.** Do not add a number to a pointer. If the field is
   missing, add it to the `struct`; the size and offset assertions stay true.
4. **Name a number that stands for something**, such as a state, a flag or a menu
   item. A plain quantity, such as a position on the screen, can stay a number.
5. **Do not guess.** A wrong name is worse than an address. If the code and the ROM
   do not show what a value is, name it `unknown_` and its offset, or `unused_` and
   its address, and add it to the list below with the reason.

A scratch global is one location that the original uses for a different purpose in
each function. Give it a role with a local alias, such as
`#define leader_lap index_b`. Do not rename the global for one of its uses.

## Exceptions

### Functions

| Function | Reason |
| --- | --- |
| The functions of [empty_functions.c](../guest/empty_functions.c) | They have no code and nothing calls them, so nothing shows what they were for. |
| `func_8007D440`, `func_8007D4E0`, `func_8007D660` in [exceptions.s](../guest/os/exceptions.s) | The symbol table names these points, but they are not functions. They lie inside the exception handler, and no code or table refers to them. |

The same file has `func_8007D874`. It is a routine of the handler, `post_exception_event`, and
not a separate function, so `function_names.h` does not list it.

### Fields and globals

These have a name that says "unknown" although code writes or copies them. In each
case no recovered code uses the value, so nothing shows its meaning.

| Source | Names | What is known |
| --- | --- | --- |
| `guest/audio_base.c` | `unknown_0c`, `unknown_10` | Words of the memory pool and the event queue. Only ever cleared. |
| `guest/audio_voices.c` | `unknown_02`, `unknown_0c`, `unknown_14`, `unknown_18` | A halfword of the voice setup is copied into the voice and not read. The other two are only cleared. |
| `guest/car_contact.c` | `unknown_98`, `unknown_9c`, `unknown_a0` | Three floats of a car's body. Only ever cleared. |
| `guest/game_flow.c` | `unused_8009b19c`, `unused_8009b1ac` | An unused pause-menu entry copies one to the other. A scan of the ROM code found no reader. |
| `guest/menu_scene.c` | `unused_800ce770` | Set to 0 in the menus. No reader was found. |
| `guest/menu_screens.c` | `unused_800ce770` | Set to 1 in a demo. No reader was found. |
| `guest/menu_screens.c` | `unknown_08`, `unknown_0a`, `unknown_0c`, `unknown_0e`, `unknown_10`, `unknown_12` | Three halfwords of a car model are copied into each part. Nothing reads them there. |
| `guest/object_lists.c` | `unknown_0e`, `unknown_10`, `unknown_12`, `unknown_e0` | The same three halfwords of a part, and a halfword of an object that is only cleared. |
| `guest/object_spawn.c` | `unknown_08`, `unknown_0a`, `unknown_0c`, `unknown_0e`, `unknown_10`, `unknown_12` | The same three halfwords, copied from the model to the part. |
| `guest/pak_notes.c` | `unknown_0a` | A halfword of a note's entry on the Controller Pak. Set to 0 in a new entry. |
| `guest/pak_volume.c` | `unknown_0a` | The same halfword, cleared when a note is erased. |
| `guest/puff_scripts.c` | `unknown_14` | An argument stored in each smoke puff. The only caller passes 0, and nothing reads it. |
| `guest/race_setup.c` | `unused_8009b19c`, `unused_8009b1ac`, `unused_80098ef4` | Cleared before a race. No reader was found. |
| `guest/song_player.c` | `unknown_02`, `unknown_06`, `unknown_09`, `unknown_30`, `unknown_35` | Values that the song player sets or copies from its setup, and never reads. |
| `guest/sound_player.c` | `unknown_02` | The same halfword of a voice setup as in the song player. Set to 0. |
| `guest/synth_envelope.c` | `unknown_44` | Only ever cleared. |
| `guest/synth_voices.c` | `unknown_0c`, `unknown_0e`, `unknown_18`, `unknown_28`, `unknown_2c` | Only ever cleared, or set to 1 (`unknown_18`). |
| `guest/task_scheduler.c` | `unused_8008d0d4` | Cleared when the first task starts. No reader was found. |

An `unknown_XX` field that no code touches holds the place of padding or of data that
nothing reads. It keeps the record's layout and needs no entry here.

### Names with a limit

These are named for what the code does with them. What they are for is not certain.

| Name | Limit |
| --- | --- |
| `turn_signs_off` | It hides the turn signs, but the game only ever sets it to 0. |
| `rdp_started` | Set at the first task. No reader was found. |
| `PAUSE_UNUSED` | A pause-menu entry that the game never shows. |
| `SCENERY_A`, `SCENERY_B` in `race_setup.c` | The five moving objects of circuit 3. What they show has not been checked. |
| The packed second words of display commands, such as `0x07018060u` | They are fields of the graphics chip's tile and rectangle commands. The name of the command says which. |

## Bugs in the original game

The source keeps the original's bugs.
[Issue 569](https://github.com/alondero/automobililamborghini-recomp/issues/569) lists
the ones found so far. Do not correct one while you rename or restructure code.
