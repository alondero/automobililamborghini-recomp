# Recovered save and Controller Pak code

Status: **behavioral source**. The game links this source instead of the recompiled original.
The save menus, the save data and the Controller Pak file library.

## Proof

`tests/test_<unit>_parity.cpp` runs each compiled function and its ROM original on the same memory. It compares every
ordered service call, all RAM outside the stack, and the result. Both outcomes of every original branch must occur, except those
listed here as impossible. [The race core page](race-core-source.md) describes the method and its limits. The comparison is not a
driving test. `tests/recovered_bodies.json` records the measured boundaries, and `tests/test_recovered_evidence.py` measures them again.

## Controller Pak menus

[guest/pak_menu.c](../guest/pak_menu.c) holds the twelve functions behind the Controller Pak screens,
runtime `0x8004E098..0x8004FC60`. They answer the buttons of the note list (screens 18 to 20) and of the
questions and messages in the menus (screens 30 and 31). They look for a Pak, load the records and save them.
Every Pak access goes through pak_files.c.

### State

| Address | Meaning |
|---|---|
| `0x800985F0` | Note under the cursor, 0 to 15 |
| `0x800985F2` | Question shown: 1 delete, 2 repair, 4 create a file, 5 load, 6 save |
| `0x800985F4` | Message shown, an index into the strings at `0x801E9EB0`; 0 is none |
| `0x800985F6` | What the next search does: 0 none, 1 report the Pak it finds, 2 continue with it, 3 scan only |
| `0x800985F8` | Port of the Pak in use for saving, or -1 |
| `0x80110F48` | Port the last scan reached, or -1 |
| `0x800A3A2C` | Result of the last scan: 0 ready, -1 no Pak, -2 unreadable |
| `0x800A3A50` | A Pak can take the records |
| `0x800A3A52` | The player declined to save |
| `0x800A3A54` | The save file exists |
| `0x800A3A56` | The records were loaded or saved, or there is no file to load |
| `0x800A3A58` | The records changed since the last save |
| `0x80098696` | Last checksum |
| `0x800A3A60` | The file just loaded, 1,792 bytes |
| `0x800A4160` | The live records, 1,792 bytes |

The strings give the message names. Messages 15 and 16 say that the Pak was removed or changed.

### Facts

- The save file is 1,792 bytes, or seven pages. It starts with the 12-byte title `TITUS LAM64`. The checksum
  follows, then its complement.
- The checksum starts at `0x4321`. For each big-endian halfword `h` from the third one on, it becomes
  `h + (sum ^ h)`. Its own two fields count as `0` and `0xFFFF`. The first four title bytes are not summed, but
  a load compares the whole title.
- A load copies the file over the live records only after the title, the complement and the checksum match.
- A new save file needs seven free pages and a free note.
- `0x80111044` is the number of notes a Pak allows and `0x80111048` the number in use.
- In the call that finds a file, the third argument is the company code `0x3630` and the fifth selects plain
  text.

### Outcomes that cannot happen

| Branch | Outcome | Why |
|---|---|---|
| `0x8004ED9C` | taken | The branch before it already handled a usable Pak without a file. |
| `0x8004F3B4`, `0x8004F53C` | taken | Search 3 returned at the top of the function. |
| `0x8004F808` | taken | This needs a ready scan, no message and port -1. A search ends that way only if the last scan returned another port, because port -1 starts another search. |
| `0x8004FA84` | not taken | The function reaches it only when no save is needed. |

### Original behavior worth knowing

- The scan for the next Pak sets the save port to -1 before it looks. A search that finds a Pak therefore always
  reports "CONTROLLER PAK CHANGED", even for the same Pak. The code for an unchanged Pak never runs with the real
  scan. The test reaches it with a stand-in scan that sometimes keeps the save port.
- A save without a Pak in the port shows "RE-INSERT YOUR CONTROLLER PAK", not "REMOVED".
- After a failed repair with result 10, the function reads the Rumble Pak flag of the save port. If that port is
  -1, it reads the word before the table. The value is only compared with zero.
- When no save file exists, this code also sets the "nothing to load" flag. The boot check does not.

### Unknown

Question 3 has no text. None of these functions sets question 3 or 4, so where question 4 is asked was not traced. Real Pak hardware was not tested.
The test uses stand-ins for the Pak and screen functions. It is not a playthrough.

The running port was also driven through the menus with scripted input. "Save" on the records page made the seven-page
file, and it was still there after a restart. A file with ten changed bytes and a correct checksum was offered at boot.
"Yes" copied it to the live records exactly, and no answer left them alone. A build without this source lost the file.

### Port behavior

The port keeps a Controller Pak for every controller, so it answers
`lambo_is_pak_automatic()` with 1; the vanilla build returns the original 0.
With that answer on:

- START at the title loads a found save file without the load question.
- A load, save or create question is answered as Yes when menu setup would
  open the question screen. `answer_automatic_prompt()` in `guest/pak_menu.c`
  runs from `guest/menu_setup.c`, so a Pak scan only queues the question and
  never performs nested I/O inside its callers. A successful save goes straight
  to the main menu without the saved confirmation message.
- A failed load or save still shows its error message.
- Entering a player name skips the Rumble Pak insertion notice, because there
  is no Rumble Pak to install.

`guest/menu_screens.c` calls `load_save_records()` in `guest/pak_menu.c` for the
title path. The parity tests of the menu screens, screen setup, Controller Pak
menus and name entry check both the original answer and the port's automatic
one, including exactly one save or load for recovery flows.

## Controller Pak files

[guest/pak_files.c](../guest/pak_files.c) holds nine functions, runtime `0x80068B10..0x80069BA0`. One scans the
ports, finds a Controller Pak and lists its notes. The others find, save, load and delete a note, repair or
format a Pak, and convert text. The Pak driver below them is not part of this file.

| Symbol | Purpose | Result |
|---|---|---|
| `func_80069710` | Scans the ports: mode 0 from port 0, 1 the port in use, 2 from the next port | 0 ready, -1 none, -2 unreadable |
| `func_80069E7C` | Repairs the Pak in use | 0 or the driver's result |
| `func_80069ED8` | Formats the Pak in use; no caller found | 0 or the driver's result |
| `func_80069F44` | ASCII to Pak characters | none |
| `func_8006A05C` | Pak characters to ASCII; no caller found | none |
| `func_8006A0D4` | Finds a note | 1 found, 0 not found, -1 to -4 a Pak error |
| `func_8006A22C` | Saves a file in place of the old one | 0 or -1 to -7 |
| `func_8006A4BC` | Loads a file | 0 or -1 to -6 |
| `func_8006A684` | Deletes a note | 0 or -1 |

### Data

| Address | Meaning |
|---|---|
| `0x8008C1D0` | Set once the controllers were started |
| `0x8008C1D4` | 256 bytes: the ASCII character of each Pak character |
| `0x80110D60` | Message queue of the driver |
| `0x80110D68` | Four Rumble Pak records, stride `0x68` |
| `0x80110F08` | Per port: a Rumble Pak is present. The motor tables follow, see [rumble Pak](system-library-source.md). |
| `0x80110F48` | Port in use |
| `0x80110F50`, `0x80110FB8` | Driver records of the Pak in use and of the Pak looked at first |
| `0x80111020` | Label of the Pak |
| `0x80111044`, `0x80111048`, `0x8011104C` | Notes allowed, notes used, free bytes |
| `0x80111050` | Notes as the driver gives them, stride 32 |
| `0x80111850` | Notes as listed, stride 56: ASCII name and extension, the same in Pak characters, size, company, game |
| `0x80112650` | Number of Rumble Paks |

### Facts

- An accessory counts as a Rumble Pak when opening it as a Pak gives result 10 and opening it as a motor does
  not give 1, 4 or 11.
- After it stops a motor it found, the scan still marks it as running. The next weak request then stops it again.
- A mode 2 scan sets the save port to -1.
- Sizes are rounded up to blocks of 32 bytes.
- Text conversion turns small letters into capitals. Any character the Pak set lacks becomes a space.
- The names of the driver results come from the messages the game shows for them. Result 5 of a find means that
  the note does not exist, but the original treats every result it does not list that way.

### Outcomes that cannot happen

| Branch | Outcome | Why |
|---|---|---|
| `0x80068EE0` | taken | It needs a Pak that uses notes but allows none. The scan would then never end. |
| `0x80069700` | taken | `func_8006A0D4` returns -4 to 1 only. |

### Suspected original bugs, kept

- The scan reads the notes again until it has as many as the Pak counted. A Pak whose count stays wrong stops the
  game there.
- The end mark of a 4-letter extension overwrites the first letter of the encoded name. The game's own save file
  has an empty extension, so this does not happen in play. Listed notes are passed in Pak characters and are not
  converted.
- The result of reading the label is not checked. If that fails, the length used for the end mark is whatever was
  on the stack.

### Unknown

The meaning of driver results outside the ones the game handles is not established here. The driver is a stand-in
in the test, so real Pak hardware was not tested.

## Controller Pak volume

[guest/pak_volume.c](../guest/pak_volume.c) holds thirteen functions that open, check, repair and format a Pak. They
use the block transfers.

| Symbol | Purpose |
|---|---|
| `func_8007A8A0` | Opens the Pak of a port |
| `func_8007B9E0` | Formats a Pak |
| `func_80083884`, `func_8007B780` | Reads the identity and fills in the driver record; two equal bodies |
| `func_800836EC` | Restores the identity from a copy |
| `func_800832D4` | Makes a new identity and counts the banks |
| `func_80083AE0` | Tells whether another Pak was put in |
| `func_80083BDC` | Reads or writes a bank's page table and its copy |
| `func_80084300` | Checks all notes and frees unused pages |
| `func_800849C4`, `func_80084B78` | Finds links between banks, and counts the links to a page |
| `func_80083210`, `func_8008326C` | Sum of bytes, and the two checksums of an identity |

`func_80084B78` used to be an empty stub in the port, because its declared range was wrong. `func_80084300` then took
an old register value as the number of links, and removed every note longer than one page when the Pak was opened. On
300 simulated Paks with undamaged notes, all 1,346 longer notes were lost with the stub and none with this source. That
comparison ran the functions alone. In the game, a Pak with a one-page and a seven-page note was unchanged after two
headless starts with this source; the old build was not run on it.

### Layout of a Pak

A block is 32 bytes and a page is 8 blocks. A bank has 128 pages, and there can be 62 banks.

| Block | Contents |
|---|---|
| 0 | Mark used to count the banks |
| 1, 3, 4, 6 | Identity, four copies |
| 7 | Label |
| 8 | Page tables, one page per bank; then their copy; then 16 note entries |

- The first page for notes is `2 * banks + 3` in bank 0 and 1 in the others.
- A table entry is the bank and the page that come next. 1 ends a note and 3 is a free page.
- The low byte of entry 0 is the sum of the table's bytes from the first note page on.

The driver record of a Pak is `0x68` bytes:

| Offset | Meaning |
|---|---|
| `0x00` | Bit 0 open, bit 1 a note was removed |
| `0x04`, `0x08` | Queue, port |
| `0x0C`, `0x2C` | Identity, label |
| `0x4C`, `0x50` | Version, number of note entries |
| `0x54`, `0x58`, `0x5C` | First block of the tables, of their copy, of the note entries |
| `0x60` | First note page |
| `0x64`, `0x65` | Banks, bank switched in |

Results: 0 good, 1 none, 2 changed, 3 inconsistent, 4 no contact, 5 bad request, 6 no data, 7 full, 8 no free
entry, 9 the note exists, 10 bad identity, 11 no memory.

### Boundary found

`func_80084B78` was declared too short, so the generated build had an empty body for it. The full body counts the
pages that link to a page. Its only caller is `func_80084300`, which runs at every opening.

With the empty body, the caller reads a register left over from the call before. That is right for the first page of
a note and wrong for the second. The note then counts as broken and is removed. This was measured on 300 simulated
one-bank Paks with undamaged notes:

| Notes | Before | After, empty body | After, full body |
|---|---|---|---|
| One page | 370 | 370 | 370 |
| Longer | 1346 | 0 | 1346 |

The game's own save has seven pages. The game itself was not run for this.

### Outcomes that cannot happen

| Branch | Outcome | Why |
|---|---|---|
| `0x80083ED0`, `0x80083EE0`, `0x80083F08` | not taken | Rounds a negative bank or page, which is an unsigned byte. |
| `0x80083EE8`, `0x80083F10` | both | They belong to that rounding. |
| `0x80083FA0`, `0x80083FB0`, `0x80084028` | not taken | The same roundings in `func_80084B78`. |
| `0x80083FB8`, `0x80084030` | both | They belong to that rounding. |
| `0x800840AC` | taken | A count of two has already ended the function. |
| `0x80083940`, `0x800839EC` | not taken | Every step before a note is removed leaves bank 0 switched in. |
| `0x8008395C`, `0x80083A08` | both | They check the bank switch that never happens there. |
| `0x80079D8C` | not taken | The result of the repair is tested twice in a row. |
| `0x8007AE70` | not taken | Loading the identity leaves bank 0 switched in. |
| `0x8007AE8C` | both | It checks that bank switch. |
| `0x8007AECC`, `0x8007AF3C` | taken | The identity was just loaded, so there are 16 entries and the first note page is 3 or more. |

### Suspected original bugs, kept

- `func_8007A8A0` checks an identity that it never read. What the stack holds does not pass, so every opening
  restores the main identity from its first good copy. Damage to the main copy alone is never noticed.
- The copy of a damaged page table is used only if its checksum equals the sum of the damaged table. That helps only
  when the checksum itself is damaged.
- A table write ignores errors of the main table. Repairs ignore all errors.
- `func_80084B78` returns the error of a failed transfer, and the caller takes it for a count.
- Counting the banks leaves the marks in block 0 of each bank.
- `func_8007B9E0` returns with the serial lock taken when the port has no usable Pak. No caller in the game reaches it.

### Difference

A damaged link can name a page above 127 in bank 7, 15 and so on. The original then marks bytes of its own stack.
This source gives them unused room of their own.

## Controller Pak blocks

[guest/pak_blocks.c](../guest/pak_blocks.c) holds nine functions that read and write one block of 32 bytes. The
volume code and the note code are built on them.

| Symbol | Purpose |
|---|---|
| `func_80083F70`, `func_80084EE0` | Reads and writes a block |
| `func_80083EFC` | Switches a bank in |
| `func_8007AF60` | Opens a Rumble Pak and prepares its two motor requests |
| `func_80084D60`, `func_80084E10` | Checksums of a block number and of a block's data |
| `func_8008418C`, `func_800850E4`, `func_8007ADE4` | Stage a read, a write, and a write in a buffer of its own |

### Data

| Address | Meaning |
|---|---|
| `0x8011C680`, `0x8011C6D0` | Last request and transfer buffer, see [serial ports](device-code-source.md) |
| `0x8011C710`, `0x8011C810` | Motor off and motor on requests, 64 bytes per port |
| `0x8011C910`, `0x8011C930` | The data of those requests: 32 zeros and 32 ones |

### Facts

- The block number checksum is a 5-bit remainder for `x^5 + x^4 + x^2 + 1`. The data checksum is an 8-bit one for
  `x^8 + x^7 + x^2 + 1`.
- Block `0x400` switches the bank. A Rumble Pak answers `0x80` there. Block `0x600` switches its motor.
- Blocks 1 to 6 hold the identity. A write to them that is not forced does nothing and reports success.
- Results: 0 good, 1 no accessory, 2 changed, 4 no contact, 11 another kind of accessory.

No branch outcome is unreachable.

### Suspected original bugs, kept

- After a bad data checksum the code asks for the accessory status and then fetches again. The status request has
  replaced the block request in the buffer, so the later tries cannot see the block.

### Difference

The original never sets the last byte of a block request, so a stray stack byte is sent there. This source always
sends `0xFF`. The test puts `0xFF` on the stack for both versions.

## Controller Pak notes

[guest/pak_notes.c](../guest/pak_notes.c) holds thirteen functions that list, find, make, read, write and delete the
notes of a Pak. The layout of a Pak, the driver record and the results are described with the
volume code. The game calls these functions through Pak files.

| Symbol | Purpose |
|---|---|
| `func_8007B130` | Copies the label |
| `func_8007B1F0` | Counts the notes |
| `func_8007B340` | Free bytes |
| `func_8007B490` | Owner, name and size of a note |
| `func_8007BDE0` | Finds a note, or a free entry |
| `func_8007BFA0` | Makes a note |
| `func_8007C424`, `func_8007C688` | Takes free pages of a bank, and clears a page |
| `func_8007C84C` | Reads or writes blocks of a note |
| `func_8007C750` | Steps to the next page of a note |
| `func_8007CC50` | Deletes a note |
| `func_8007CF30`, `func_8007D168` | Frees a chain of pages, and sums the bytes of a page |

### Note entry

| Offset | Meaning |
|---|---|
| `0x00`, `0x04` | Game and company; a free entry has 0 |
| `0x06` | First page: bank and page |
| `0x08` | State. Bit 1: the note was written |
| `0x0C`, `0x10` | Extension, 4 letters; name, 16 letters |

### Facts

- Sizes and offsets must be whole blocks. The size of a note is found by counting its pages.
- A note that was never written cannot be read: result 6. The first write sets the bit.
- Deleting reads every page for a sum that nothing uses.
- Only result 2, another Pak, stops a request at the first check. Other errors show at the next transfer.

### Outcomes that cannot happen

| Branch | Outcome | Why |
|---|---|---|
| `0x8007BE04`, `0x8007BE7C` | not taken | They round a negative offset or size, which was refused before. |
| `0x8007BE90` | taken | The size is at least one block. |
| `0x8007C138` | not taken | A search without a match has already returned an error. |
| `0x8007C47C` | taken | It needs a first page above 256. The most is 127, with 62 banks. |

### Suspected original bugs, kept

- `func_8007BFA0` never sets the state byte of a new note. If the stack leaves bit 1 set there, a note that was never
  written can be read. It also ignores a failure to find the free space.
- `func_8007B490` follows the wrong table when the first link it reads leaves the bank. A chain that ends in anything
  but 1 makes it read the table again without end. The test stops such cases with a transfer error.
- `func_8007CF30` frees the page with the same number in the wrong bank when a chain leaves the bank.
- `func_8007C688` loses write errors.
- `func_8007C424` does not clear the last page it takes when the bank runs out.

The cross-bank faults need a Pak with more than one bank. The port's Pak has one.
