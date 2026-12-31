# Recovered audio code

Status: **behavioral source**. The game links this source instead of the recompiled original.
The audio thread, the sequence and sound players and the synthesizer. [Engine audio](engine-audio.md) covers the sound requests above them.

## Proof

`tests/test_<unit>_parity.cpp` runs each compiled function and its ROM original on the same memory. It compares every
ordered service call, all RAM outside the stack, and the result. Both outcomes of every original branch must occur, except those
listed here as impossible. [The race core page](race-core-source.md) describes the method and its limits. The comparison is not a
driving test. `tests/recovered_bodies.json` records the measured boundaries, and `tests/test_recovered_evidence.py` measures them again.

## USA sound startup and music

Source: `guest/music_player.c`. Nine functions run on the game thread. The sound effect
requests are in [engine audio](engine-audio.md), the thread in
audio thread.

### What it does

- `func_80066C10` (boot): sets up a heap of `0x3E800` bytes at `0x800CFA40`, starts the
  audio thread, and reserves `0x5000` bytes for the effect bank and `0xA000` bytes each
  for the song bank and the song. The output rate it asks for is 22,050 samples a second.
- `func_80066D48` (boot): unpacks the effect bank and gives every sound a slot in the
  sound player, for at most 86 sounds. The slot, or -1, goes to `0x8010E270`.
- `func_80067328`: sets the echo of a sound.
- `func_80067428`: returns 1 when a sound's state is not 0, else 0.
- `func_800674C0`: stops the music, unpacks a song and prepares it. The song plays from
  its start to its end for ever. The first call also makes the music player and loads
  the instruments, so a later call with another bank would not load it.
- `func_80067630`: stops the music. The player and the instruments stay.
- `func_80067658`, `func_800676B4`, `func_80067720`: start, stop, set the volume. Start
  does nothing while music plays; the other two do nothing while none plays.

A song is a standard MIDI file: the library checks for its `MThd` mark.

### Data

| Address | Meaning |
|---|---|
| `0x8010E240` | Heap record |
| `0x8010E250`, `0x8010E254`, `0x8010E258` | Effect bank, song, song bank |
| `0x8008C1A0` | Number of sounds with a slot |
| `0x8008C1A4`, `0x8008C1A8` | Song prepared; music playing |
| `0x8008C1AC`, `0x8008C1B0`, `0x8008C1B4` | Sound player, music player, song record |

### Points to know

- Each start, stop and volume change of a song goes through `lambo_music()`, so that the
  port can play [the player's own music](music.md) and silence the song under it.
- `func_800676B4` waits in a loop until the audio thread has stopped the music. The port
  answers its state question natively (`src/lambo_audio_override.cpp`) and lets other
  threads run there. The guest source must keep calling `func_80079720`.
- The original leaves two setup fields unset on its stack: the word at `+0x0C` of the
  synthesizer setup and the byte at `+0x09` of the music player setup. The replacement
  sets both to 0. The synthesizer start does not read the first. The music player copies
  the second to its `+0x35`; what it does there is unknown. The test leaves both out.

Every branch outcome is reached. The library calls are stand-ins, so nothing here
proves how the music sounds.

## USA audio thread

Source: `guest/audio_thread.c`. The game thread runs `func_80067770` once at boot. The
others run on the audio thread, number 3.

### What it does

- `func_80067770`: sets the output rate, works out the buffer sizes, reserves the
  memory, makes three message queues and starts the thread.
- `func_80067B98`: the thread. For each retrace message it sends one audio task, waits
  for its end and remembers its buffer. Message 4 does nothing. Message 10 ends the
  thread, but the scheduler sends its clients only 1 and 4.
- `func_80067CF0`: one audio frame. It gives the last buffer to the audio interface, asks
  the synthesizer for a command list and sends the RSP task. It returns 0, and sends
  nothing, when the command list is empty.
- `func_80068230`, `func_80067FB4`, `func_8006828C`: a cache of 20 ROM pages of `0x800`
  bytes for the sound data. The synthesizer asks for bytes at a ROM address. A hit
  returns the page. A miss takes a free page and starts a ROM read without waiting.
  Each frame frees the pages that the frame before did not use.
- `func_80067F5C`: a check for an empty audio buffer that has no effect.

### Buffer size

Samples = output rate * retraces / 60, rounded up, then up to a multiple of 16. A frame
asks for that number, less what the audio interface still holds, plus 96, rounded down
to a multiple of 16. It never asks for less than the size minus 16.

### Data

| Address | Meaning |
|---|---|
| `0x8010E350` | Three audio tasks, `0x90` bytes each, used in turn |
| `0x8010E348` | Two command lists, used in turn (`0x8008C1C8`) |
| `0x80110770`, `0x80110774`, `0x80110778` | Least, normal and most samples |
| `0x801105D4`, `0x801105D8` | Used pages by rising ROM address; free pages |
| `0x801105E0` | The 20 page records, `0x14` bytes each |
| `0x80110780` | 15 ROM read requests, counted by `0x8008C1C4` |
| `0x8008C1C0` | Audio frame counter |

### Save states

A save state replaces all guest RAM, also the stack of this thread, and may come from
another build. It can only be loaded while the thread waits for a message. So the thread
keeps nothing on its stack that it needs after a wait, and both waits are in its own
body. The test fills the replacement's stack frame with noise at every wait.

### Unreachable outcome

`0x80066FD0` taken: the thread tests its quit flag before the first message, just after
it cleared it.

### Original behavior kept on purpose

- With no free page left, `func_80067FB4` returns the address of a page record instead
  of sound data. That is probably a bug: the voice would play noise.
- More than 15 misses in one frame would use a read request past the end of the table,
  where the queue starts. There is no check.
- `func_80067F5C` clears its flag only when it is clear already.

The stand-ins answer at once, so timing between threads is not tested.

## Audio library: common part

`guest/audio_base.c` holds twelve small functions that the players and the mixer share. They run on the game thread and
the audio thread. They use RAM only.

| Symbol | Runtime | Size | Purpose |
|---|---|---:|---|
| `func_80076870` | `0x80075C70` | `0x34` | Sets up a memory pool |
| `func_800768B0` | `0x80075CB0` | `0x54` | Takes memory from a pool |
| `func_80079890` | `0x80078C90` | `0x30` | Takes an item out of a list |
| `func_800798C0` | `0x80078CC0` | `0x24` | Puts an item after another one |
| `func_8007FCB0` | `0x8007F0B0` | `0xAC` | Drops waiting events of one type |
| `func_8007FD5C` | `0x8007F15C` | `0x70` | Drops all waiting events |
| `func_8007FDCC` | `0x8007F1CC` | `0x124` | Posts an event |
| `func_8007FEF0` | `0x8007F2F0` | `0x8C` | Takes the next event |
| `func_8007FF7C` | `0x8007F37C` | `0x74` | Sets up an event queue |
| `func_80078FE8` | `0x800783E8` | `0x4C` | Reads a MIDI number of any length |
| `func_80079468` | `0x80078868` | `0x50` | Reads 32 bits |
| `func_800794B8` | `0x800788B8` | `0x30` | Reads 16 bits |

- A pool gives out memory in steps of 16 bytes and never takes it back. It returns 0 when there is no room. Some callers
  pass a file name and a line number. They are not used.
- A list item begins with a link to the next and to the previous item. The head of a list has the same form.
- An event queue is 20 bytes: a free list at 0, a waiting list at 8 and an unused word at 16. An entry is 28 bytes: the link, a
  delay at 8 and 16 bytes of event at 12. The first halfword of an event is its type.
- A delay counts in microseconds from the event before it. A new event goes after the ones of the same time. A dropped
  event gives its delay to the next one, so the rest keep their time.
- A delay of `0x7FFFFFFF` means after all others. Such an event follows the last one at once.
- The queue functions turn interrupts off with `osSetIntMask(1)` and put the old mask back.
- `func_8007FEF0` returns the delay. An empty queue gives type -1 and a delay of 0.

Original behavior kept:

- An event is lost without notice when the queue has no free entry.
- The pool aligns its start but does not take the skipped bytes off its size. It can give out up to 15 bytes after the end of
  its memory.

Outcomes listed as unreachable, both in `func_8007FDCC`:

- `0x8007F260` taken needs a queue at address -8.
- `0x8007F2D0` not taken needs a null item, but the null case has already left the loop.

## Audio library: effect player

`guest/sound_player.c` holds sixteen functions. They play the sound effects of a bank file. The game's calls only post events. The
mixer calls `func_8007699C` when an event is due.

| Symbol | Runtime | Size | Purpose |
|---|---|---:|---|
| `func_80076910` | `0x80075D10` | `0x7C` | Drops the events of one sound |
| `func_8007699C` | `0x80075D9C` | `0x548` | Runs the events that are due |
| `func_80076EE4` | `0x800762E4` | `0x134` | Sets up the player |
| `func_80077124` | `0x80076524` | `0x104` | Turns the offsets of a bank file into addresses |
| `func_80077270` | `0x80076670` | `0x9C` | Prepares a sound in a free place |
| `func_80077310` | `0x80076710` | `0x50` | Frees a place |
| `func_80077360` | `0x80076760` | `0x28` | Takes the player off the mixer |
| `func_80077390` | `0x80076790` | `0x14` | Selects a sound for the calls below |
| `func_800773B0` | `0x800767B0` | `0x20` | State of the selected sound |
| `func_800773D0` | `0x800767D0` | `0x54` | Sets its pitch |
| `func_80077430` | `0x80076830` | `0x58` | Sets its echo |
| `func_80077490` | `0x80076890` | `0x58` | Sets its pan |
| `func_800774F0` | `0x800768F0` | `0x58` | Sets its volume |
| `func_80077550` | `0x80076950` | `0x64` | Plays it if it is stopped |
| `func_800775C0` | `0x800769C0` | `0x48` | Plays it after a delay |
| `func_80077610` | `0x80076A10` | `0x4C` | Stops it |

`func_8007699C` chooses by event type with the ROM jump table at `0x8008ED78`, 9 entries:

| Type | Event | Action |
|---:|---|---|
| 0 | Play | Borrows a voice and sends all values, if the sound is stopped |
| 1 | Stop | Fades out within the release time |
| 2 | Pan | |
| 3 | Volume | Reached within 1 ms |
| 4 | Pitch | At least 0.0001 |
| 5 | Idle | Posts itself again after 16 ms. The table entry does nothing: a test before the table handles this type. |
| 6 | Decay | Follows the attack. A decay time of -1 holds the sound. |
| 7 | End | Gives the voice back |
| 8 | Echo | |

- A sound's state is 48 bytes: voice at 0, sound at `0x1C`, priority at `0x20`, pitch at `0x24`, state at `0x28` (0 stopped, 1 playing,
  2 ending), volume at `0x2C`, pan at `0x2E`, echo at `0x2F`. Changes to a stopped sound are kept for its next start.
- The volume is the envelope volume times the sound's volume, divided by 127. The pan is the sum of both pans less 64, held within 0 to 127.
- Envelope times are divided by the pitch. A result above `0x7FFFFFFF` becomes `0x7FFFFFFF`.
- A bank file begins with `B1` (`0x4231`), then the number of banks and their offsets. Flags mark shared parts that already have addresses.

Two compiler-private conventions matter to the build:

- `func_80076910` takes the queue in `s2` and the sound in `s3`. Its only caller is `func_8007699C`. The source reads both registers in the
  entry point and gives the caller its own copy of the code. The entry has no other caller, so it can be dropped once both are replaced.
- `func_80076EE0` is a declared fragment that begins at the last word of `func_8007699C` and covers `func_80076EE4`.

Every branch outcome is reached. A decay event for a place without a sound would read address 0. Nothing posts one, and the
test does not either. A pitch that is not a number is not tested, because the recompiled code stops on it.

## Audio library: song and instrument data

`guest/song_data.c` holds eleven functions. They prepare loaded files and read the one track of a standard MIDI file.

| Symbol | Runtime | Size | Purpose |
|---|---|---:|---|
| `func_80077030` | `0x80076430` | `0xEC` | Turns the offsets of an instrument into addresses |
| `func_80077228` | `0x80076628` | `0x40` | The same for a file of songs. No caller was found. |
| `func_80078FA0` | `0x800783A0` | `0x1C` | Marks the place in a track. No caller was found. |
| `func_80078FBC` | `0x800783BC` | `0x1C` | Goes to a marked place |
| `func_80078FD8` | `0x800783D8` | `0x8` | Ticks read so far |
| `func_80079034` | `0x80078434` | `0x184` | Reads the next event |
| `func_800791B8` | `0x800785B8` | `0x120` | Finds a time in a track |
| `func_800792D8` | `0x800786D8` | `0xE4` | Seconds to ticks. No caller was found. |
| `func_800793BC` | `0x800787BC` | `0x54` | Ticks to seconds. No caller was found. |
| `func_80079410` | `0x80078810` | `0x58` | Ticks before the next event |
| `func_800794E8` | `0x800788E8` | `0xD8` | Opens a MIDI file |

- An instrument has 16 bytes, then the addresses of its sounds. A sound leads to an envelope, a key range and a wave. A flag in the
  instrument, the sound and the wave keeps shared parts from being moved twice.
- Wave data lies in the cartridge. Its address is relative to a second base. Packed waves (format 0) also have a code book.
- The track record is 28 bytes: file at 0, first event at 4, cursor at 8, ticks at `0x0C`, length at `0x10`, beats per tick at `0x14`,
  ticks per beat at `0x18`, running status at `0x1A`.
- The reader takes MIDI files of format 0 with one track. It does not take time code. On another file it stops, and the
  first event keeps its old address.
- `func_80077030` has a third argument that its caller leaves unset. It is not used.

Original behavior kept:

- Only the tempo and the end of track are known meta events. Another one leaves the event record as it was. Its length and data are then
  read as events.
- `func_80079410` compares with the file's length, not the track's.

One difference: `func_800791B8` leaves its event record unset before the first event. The source sets a type. It shows only if a track begins
with an unknown meta event.

Outcomes listed as unreachable in `func_800792D8`: `0x80078748` not taken, `0x8007877C` taken and not taken. They follow a
conversion error flag, which the recompiler does not model. The console uses that path for results of 2^31 and more. The source follows
the console there: 2^31 to 2^32 converts, more gives all ones. The test covers results below 2^31 and negative ones.

## Audio library: song player

`guest/song_player.c` holds twenty-five functions. They play a MIDI track with the instruments of a bank. The game's calls only post
events. The mixer calls `func_8007867C` when an event is due. It reads the track one event ahead.

| Symbol | Runtime | Size | Purpose |
|---|---|---:|---|
| `func_80077660` | `0x80076A60` | `0x54` | Gives a channel an instrument |
| `func_800776B4` | `0x80076AB4` | `0x80` | Resets a channel |
| `func_80077734` | `0x80076B34` | `0xB4` | Prepares all channels for a bank |
| `func_800777F0` | `0x80076BF0` | `0x24` | Time left of a volume change |
| `func_80077814` | `0x80076C14` | `0x88` | Volume of a note |
| `func_8007789C` | `0x80076C9C` | `0x12C` | Fades a note out |
| `func_800779C8` | `0x80076DC8` | `0xA8` | Tells whether a note ends in time |
| `func_80077A70` | `0x80076E70` | `0x70` | Frees a note |
| `func_80077AE0` | `0x80076EE0` | `0xDC` | Posts the next track event and runs the loop |
| `func_80077BBC` | `0x80076FBC` | `0x78` | Tempo change |
| `func_80077C34` | `0x80077034` | `0x48` | Pan of a note |
| `func_80077C7C` | `0x8007707C` | `0x74` | Finds the note a key holds |
| `func_80077CF0` | `0x800770F0` | `0x70` | Takes a free note |
| `func_80077D60` | `0x80077160` | `0xFC` | Finds the sound for a key and velocity |
| `func_80077E5C` | `0x8007725C` | `0x818` | Carries out a MIDI message |
| `func_8007867C` | `0x80077A7C` | `0x624` | Runs the events that are due |
| `func_80078CA0` | `0x800780A0` | `0x104` | Ends tremolo and vibrato of a note |
| `func_80078DA4` | `0x800781A4` | `0x70` | Resets all channels |
| `func_80078E14` | `0x80078214` | `0x180` | Sets up the player |
| `func_800795C0` | `0x800789C0` | `0x3C` | Sets the loop |
| `func_80079600` | `0x80078A00` | `0x34` | Sets the track |
| `func_80079640` | `0x80078A40` | `0x34` | Sets the bank |
| `func_80079680` | `0x80078A80` | `0x3C` | Sets the volume |
| `func_800796C0` | `0x80078AC0` | `0x30` | Plays |
| `func_800796F0` | `0x80078AF0` | `0x30` | Stops |

Jump tables in the ROM:

| Function | Table | Entries | Index | Entries that act |
|---|---|---:|---|---|
| `func_8007867C` | `0x8008EF88` | 24 | Event type | 0, 2, 5 to 7, 9 to 17, 22, 23 |
| `func_80077E5C` | `0x8008EDB0` | 97 | Message status, less `0x80` | 0, 16, 32, 48, 64, 80, 96 |
| `func_80077E5C` | `0x8008EF34` | 21 | Controller, less 7 | 0, 3, 9 |

- Event types: 0 track event due, 2 MIDI message, 5 end of a note, 6 decay after the attack, 7 tempo, 9 idle, 10 volume, 11 loop, 12
  channel priority, 13 track, 14 bank, 15 play, 16 song over, 17 stop, 22 tremolo, 23 vibrato.
- Messages: `0x80` key up, `0x90` key down, `0xA0` key pressure, `0xB0` controller, `0xC0` instrument, `0xD0` channel pressure,
  `0xE0` pitch bend. Pressure sets the velocity of notes that sound.
- Controllers: 7 volume, 10 pan, 16 priority, 64 pedal, 91 echo. Controller 93 is tested for and ignored.
- A channel is 16 bytes, a note 56. The note's voice is at 4, so an event names a note by its address or by its address plus 4.
- The volume multiplies tremolo, velocity, envelope, channel, sound and song volume. The result is 0 to 32767.
- A stopped song fades every note within 50 ms. The event for the end of the song comes after all others.
- The loop count of -1 repeats for ever. The game sets the loop to the whole track.
- The game passes no functions for tremolo and vibrato (`func_800674C0`), so both stay off. The code for them is recovered and tested.

`func_80077E5C` takes the message in `a0` and the player in `s1`, a compiler-private convention. Its only caller is
`func_8007867C`. The source reads the register in the entry point and gives the caller its own copy. The entry can be dropped once both are replaced.

Original behavior kept:

- `func_80077734` resets the channel after the last one, where it should reset the percussion channel. The game has 16 channels, so the
  reset writes 12 bytes past the channel table. They fall into the first note
  record. Taking a free note sets those bytes again. A note that sounds at that moment would lose its voice. No game run checked this,
  and it needs a bank with percussion.
- A bank without any instrument would send `func_80077734` past the end of its table.
- When the loop goes back, the time to the next event is still the one read at the end of the loop.
- The halfword at `0x30` is set to 255 and not read here.

One difference: the original leaves its track event record unset. The source clears the type, so a first unknown meta event does nothing.

Outcomes listed as unreachable:

- `func_80077D60`, `0x8007719C` not taken: the sum of two places in the table is never negative.
- `func_80077E5C`, `0x80077450` not taken and `0x8007747C` both ways; `func_8007867C`, `0x80077CA4` not taken and `0x80077CD0` both ways. They
  follow a conversion error flag for a tremolo value of 2^31 or more. The recompiler does not model that flag. Negative
  values are tested and give 255, as in the original.

## Audio library: mixer

`guest/audio_mixer.c` holds ten functions. They own the voices of the audio microcode, run the players and build one audio
command list. The audio thread calls them.

| Symbol | Runtime | Size | Purpose |
|---|---|---:|---|
| `func_800798E4` | `0x80078CE4` | `0x38` | Stops the library |
| `func_8007991C` | `0x80078D1C` | `0x34` | Starts the library once |
| `func_80079A98` | `0x80078E98` | `0x58` | Microseconds to samples, in whole blocks of 16 |
| `func_80079AF0` | `0x80078EF0` | `0x38` | Puts a voice on the ended list |
| `func_80079B28` | `0x80078F28` | `0x60` | Moves the ended voices to the free list |
| `func_80079B88` | `0x80078F88` | `0x18` | Gives an update record back |
| `func_80079BA0` | `0x80078FA0` | `0x30` | Takes an update record |
| `func_80079BD8` | `0x80078FD8` | `0x298` | Builds the command list of one frame |
| `func_80080690` | `0x8007FA90` | `0x9C` | Takes a player off the mixer |
| `func_80080880` | `0x8007FC80` | `0x8` | Clears the list of players |

- The word at `0x8008D0F0` points to the mixer, or is 0. `func_80079E70` builds the mixer.
- Mixer fields: players at `0x00`; free, used and ended voices at `0x04`, `0x0C` and `0x14`; time of new updates at
  `0x1C`; time in samples at `0x20`; free update records at `0x2C`; output stage at `0x38`; sample rate at `0x44`; block limit at
  `0x48`.
- A player begins with a link, its own address, a function and, at `0x10`, the sample of its next turn. The function returns the
  microseconds until the next turn.
- One frame first runs every player that is due within it, the earliest first. Among equal ones the first in the list goes first. Then it
  makes the blocks. Each block starts with the command `07000000 00000000`.
- The sample time of an update is rounded down to 16 samples.
- The command count is in units of 8 bytes.

Outcomes listed as unreachable, both in `func_80079BD8`:

- `0x8007904C` taken needs an empty player list, but the function has just left in that case.
- `0x80079128` taken needs a player that removes the last player during its turn. No player does so. The original would then
  read address `0x10`.

## USA synthesizer: assembly

Source: `guest/synth_setup.c`. It builds the synthesizer once at boot.

### What it does

- `func_80079E70`: takes memory from the audio pool, builds the output, one bus with its
  voice mixer, the echo mixer and all channels, and connects them. Then it chains the free
  updates.
- `func_80081120`: puts an echo after the voices of a bus and connects it to the echo mixer.
  Without an echo the voice mixer is connected directly.

### Data

| Record | Size | Contents |
|---|---|---|
| Synthesizer | `0x4C` | Channel lists, times, mixers. The game reaches it through `0x8008D0F0` |
| Bus | `0x4C` | Voice mixer, then echo at `0x20` |
| Channel | `0xDC` | Reader at `0x10`, resampler at `0x58`, envelope at `0x8C`, delay at `0xD8` |
| Update | `0x1C` | One change of a voice |

A block has at most 160 samples. The game asks for 32 channels, 50 updates and echo kind 2.

All branch outcomes are reached. The stages come from other units. The test answers for
them and checks the order and the arguments of every call.

### Original behavior kept on purpose

Memory that the pool cannot give is not checked.

## Audio library: voices

`guest/audio_voices.c` holds twelve functions. A voice of a player borrows one of the voices of the audio microcode. The
functions here borrow it, change it and give it back.

| Symbol | Runtime | Size | Purpose |
|---|---|---:|---|
| `func_80080040` | `0x8007F440` | `0xE8` | Finds a microcode voice |
| `func_80080128` | `0x8007F528` | `0x140` | Borrows it for a player's voice |
| `func_80080270` | `0x8007F670` | `0x8C` | Sets the wave |
| `func_80080300` | `0x8007F700` | `0x84` | Sets the pan |
| `func_80080390` | `0x8007F790` | `0x9C` | Moves the volume within a time |
| `func_80080430` | `0x8007F830` | `0x84` | Sets the pitch ratio |
| `func_800804C0` | `0x8007F8C0` | `0x94` | Sets the echo |
| `func_80080560` | `0x8007F960` | `0x78` | Stops the voice |
| `func_800805E0` | `0x8007F9E0` | `0xB0` | Gives the microcode voice back |
| `func_80080730` | `0x8007FB30` | `0x50` | Hundredths of a semitone to a pitch ratio |
| `func_80080780` | `0x8007FB80` | `0xE4` | Starts a voice with all its values |
| `func_80080870` | `0x8007FC70` | `0x10` | Sets the priority |

- The search first takes a voice that has just ended, then a free one. Otherwise it takes the least important voice in use whose
  priority is not above the new one. Among equals the last in the list is taken. A voice that is already being taken is skipped.
- A voice taken from another sound fades out in 448 samples and stops after 512. The new sound starts then. The delay is at `0xD8` of
  the microcode voice.
- A change is an update record of 28 bytes. It goes to the first stage of the voice's sound chain with parameter 3.
- Update types: 0 give back, 7 pitch, 11 volume, 12 pan, 13 start, 14 wave, 15 stop, 16 echo.
- A change is dropped without notice when the voice has no microcode voice or no record is free.
- The pitch ratio multiplies powers of the constants at `0x8008F110` (1.0005778) and `0x8008F114` (0.99942255).

Original behavior kept:

- `func_80080128` does not check its first update record. With none free it would write near address 0. The test always gives one.
- `func_800805E0` leaves the microcode voice with the player when it needs a record and none is free.

Outcomes listed as unreachable: `0x8007F914` not taken in `func_800804C0` and `0x8007FBC0` not taken in `func_80080780`.
Both test an unsigned byte for a negative value.

Unknown: the halfword at 2 of a voice setup is copied to the voice, and nothing here reads it. Both players set it to 0.

## USA synthesizer: samples, pitch and mixers

Source: `guest/synth_voices.c`. The synthesizer is a chain of stages. Each stage asks the
one before it for samples and appends commands for the audio microcode. A voice is a
reader, a resampler and an envelope. The voices meet in a voice mixer. The echo, the echo
mixer and the output follow.

### What it does

| Stage | New | Settings | Run |
|---|---|---|---|
| Reader | `func_80080AF4` | `func_80081310` | `func_800814E4` 16-bit, `func_800819BC` packed |
| Resampler | `func_80080A6C` | `func_80081E60` | `func_80081F4C` |
| Voice mixer | `func_80080A18` | `func_80082DC0` | `func_80082DF0` |
| Echo mixer | `func_800809C4` | `func_800811C0` | `func_800811F0` |
| Output | `func_80080980` | `func_80082ED0` | `func_80082F04` |

- `func_80086A10` fills in the start that all stages share. `func_80086990` copies bytes.
- `func_80081890` loads and unpacks frames for the packed reader. A frame is 9 bytes for 16
  samples.
- The game stores the ROM addresses of the run and settings functions in each stage.

`func_80081E60` uses the jump table at `0x8008F140`, 9 entries. It is a `switch` here.

### The 16-bit reader

`func_800814E4` has no direct caller. `func_80081310` stores its address when a sound's
kind byte is 1. The game loads two banks, at ROM `0x2FA130` (86 effects) and `0x34CC60`
(116 instrument sounds). All 202 sounds have kind 0, which is packed. So this game never
runs the function.

### A private calling convention

`func_80081890` takes its arguments in the registers `s0` to `s6`. C cannot say that. The
logic is a static helper that its caller uses. The original entry only moves the
registers and calls the helper. The test runs the entry with the original registers.

### Unreachable outcomes

- `func_80081310`: `0x80080780`, `0x80080790` and `0x80080798` check a division by the
  constant 9 for zero and overflow.
- `func_800814E4`: `0x80080B88` taken needs 2^31 samples or more. `0x80080C3C` not taken
  needs more silence than samples asked for.

### Original behavior kept on purpose

- A reader does not move its position on once it is past the end of its sound.
- The mixers store the most sources they can hold, but never check it.
- `func_80081310` leaves no defined result. Its callers ignore it.

The tests compare the command lists, not the sound the microcode makes from them.

## USA synthesizer: envelope

Source: `guest/synth_envelope.c`. The envelope is the last stage of a voice. It sets the
volume, the side and the echo share, and mixes the voice into the main and echo buffers.

### What it does

- `func_80080B9C`: new envelope, silent, with volumes at 1.
- `func_80082274`: settings. Setting 3 appends an update to the list. Setting 4 stops the
  voice, 9 starts it. All others go on to the resampler.
- `func_8008286C`: run. It mixes up to the sample of each update, applies the update, frees
  it, then mixes the rest.
- `func_80082524`: the commands for one part. After a change it sends both volumes, targets
  and rates again.
- `func_80082354`: the rate of a volume ramp, as 16.16. It is the factor for 8 samples.
- `func_800827BC`: the volume some samples into a ramp, so that a new ramp starts there.
- `func_80082188` splits a number into a part from 0.5 to 1 and a power of two.
  `func_80082160` is the reverse.

Updates, by type: 0 frees the channel, 11 volume, 12 side, 13 start, 14 new sound, 15 stop,
16 echo share. The others are passed on as settings. `func_8008286C` uses the jump table at
`0x8008F190`, 17 entries. It is a `switch` here.

Volumes are squared before use. The volume never goes below 1, because a ramp is a repeated
multiplication.

### Data

| Address | Meaning |
|---|---|
| `0x8008D3A0` | Share of one side in 128 steps, 32767 down to 0. The other side is mirrored |
| `0x8008D4A0` | Eight base-2 logarithms, for the middle of each sixteenth from 8/16 |
| `0x8008F180`, `0x8008F188` | Natural logarithm of 2; 65535 |

### Private calling conventions

`func_80082354`, `func_80082524` and `func_800827BC` take arguments in registers that C
cannot name. Their logic is in static helpers that `func_8008286C` uses. Each original
entry only moves the registers and calls its helper. The tests run the entries with the
original registers.

### A ramp that was missing

`func_80082354` was replaced by an empty body in the port. Then its two results are wrong:
the rate is the low half of a leftover pointer, and the fraction keeps its old value. Every
volume or side change of every voice uses them. The recovered body gives the ramps of the
original. So the sound of the port changes: volumes move to their targets at the original
rate.

Recordings of the port confirm it. On the menu-to-race replay the menu music is 0.3 dB
quieter with the ramps than without them. With only the old fault put back, the level
returns. The pan stays the same within the difference between two runs. Nobody has
compared them by ear.

### Unreachable outcome

`func_800827BC`, `0x80081BFC` not taken: it corrects a negative rate fraction. The fraction
is a 16-bit number without sign.

### Notes

- `func_80082188` never ends for infinity. Its callers cannot pass it.
- The logarithm table has only 8 steps, so a ramp misses its target by a small amount.
  The next change sets the exact value.
- The field at `0x44` is only ever cleared.

## USA synthesizer: echo

Source: `guest/synth_effects.c`. The echo keeps the past of the echo buffers in a ring in
RAM. A list of taps reads the ring at one age and writes it back at another.

### What it does

- `func_80080CE0`: builds an effect from a description. `func_80087324` sets its source.
- `func_8008733C`: run. It joins left and right, stores them in the ring, runs all taps and
  returns their sum for both sides.
- `func_80086B90` and `func_80086D18`: store and load samples, in two parts when they cross
  the end of the ring.
- `func_80086EA4`: loads the output of a tap. With a chorus it reads a little faster or
  slower. `func_80086A30` gives the swing, a triangle wave.
- `func_80080C40` and `func_80086AD8`: set up and run a low-pass filter.
- `func_800870C8`: changes one number of one tap.

### Descriptions

A description is the number of taps, the length in samples, then 8 numbers for each tap:
input age, output age, feed back, feed forward, gain, chorus rate, chorus depth, cutoff.

| Kind | Address | Taps | Length |
|---|---|---|---|
| 1 | `0x8008D210` | 3 | 4000 |
| 2 | `0x8008D278` | 4 | 4000 |
| 3 | `0x8008D328` | 1, chorus | 800 |
| 4 | `0x8008D350` | 1, chorus | 800 |
| 5 | `0x8008D300` | 1 | 8000 |
| 6 | given by the caller | | |
| other | `0x8008D378` | 0 | 0 |

The game asks for kind 2. The names of the kinds in the source are guesses from the
numbers.

### Jump tables

| Function | Table | Entries |
|---|---|---|
| `func_80080CE0` | `0x8008F120` | 6 |
| `func_800870C8` | `0x8008F1E0` | 8 |

Both are a `switch` here.

### Unreachable outcomes

- `func_80080C40`, `0x800800AC` taken: skips a loop with a constant count.
- `func_800870C8`, `0x800864E0` taken: a number from 0 to 7 is not below 8.

### Original behavior kept on purpose

- The run function wants to reuse the output of the tap before as the next input. It adds
  the age where it should subtract it, so the two places almost never match and the samples
  are loaded again. This is probably a bug. The sound is the same, with more work.
- A tap with a feed-forward share and neither chorus nor filter is stored twice.
- A ring of 65536 samples or more would never be cleared to its end, because the counter has
  16 bits. No description in the ROM is that long.
