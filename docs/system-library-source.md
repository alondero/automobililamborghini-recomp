# Recovered system library

Status: **reference source**. The host replaces this code or the recompiled original runs, so the game does not link it.
Threads, messages, interrupts, devices and start-up of the console library in the ROM.

## Proof

The game does not link this source. Compiled functions are compared with the ROM by `tests/mips_parity.h`, a small interpreter that
runs both versions on the same memory. It logs each device access, coprocessor and cache operation and service call in order, with a
digest of memory. Both outcomes of every original branch must occur, except those listed here as impossible.
Device values are made up by the tests, so this does not prove behaviour on real hardware.
Hand-written assembly in `guest/os/*.s` must assemble to the exact ROM bytes; `tests/test_library_assembly.py` checks it.

## Program entry

`guest/os/start.s` holds `BootClearDMATable`, runtime `0x80000400`. It clears `0x8F210` bytes from `0x8008FCD0`, sets the stack pointer to `0x80091CD0` and jumps to `BootMain`. It was written in assembly, because C cannot set the stack pointer. The recompiled original still runs as the runtime's entry point.

## Rumble Pak motors

[guest/os/rumble.c](../guest/os/rumble.c) is the reference source of the ROM's four Rumble Pak functions, runtime
`0x80069BA0..0x80069F18`.

**The game does not link this source. The host versions in `src/libultra_stubs.c` stay installed**
(`NATIVE_OVERRIDES` in `scripts/gen_syms_toml.py`). They drive the player's controller. They also leave out the
check for a Rumble Pak, so rumble works while the port presents a Controller Pak. The test runs the ROM's code and
this source in an interpreter. It proves only that they match, with stand-ins for the motor driver. See [rumble triggers](rumble-triggers.md) for the callers.

| Symbol | Purpose |
|---|---|
| `func_8006A7A0` | Starts the motor of a port |
| `func_8006A82C` | Stops it |
| `func_8006A8B4` | Requests a strength, 80 at most |
| `func_8006A910` | Every update: turns the requests into motor pulses |

| Address, one word per port | Meaning |
|---|---|
| `0x80110F08` | Rumble Pak present; every function skips the port when this is 0 |
| `0x80110F18` | Motor running |
| `0x80110F28` | Requested strength |
| `0x80110F38` | Pulse counter |

### Facts

- The motor has one strength. Weaker rumble is made of short pulses.
- 71 and above keep the motor on. 1 to 5 stop it, open the Rumble Pak again and clear the request. 0 does nothing.
- From 6 to 70, each update adds `strength^3 / 512 + 4` to the counter and stops the motor. At 256 the update
  subtracts 256 and starts the motor instead.
- The motor state does not change when the driver returns 4, which means it could not reach the pack.

### Outcomes that cannot happen

| Branch | Outcome | Why |
|---|---|---|
| `0x80069CE4` | not taken | It tests bit 27 of the strength, after the limit of 80. |

That test is dead code in the original, so the source leaves it out.

## System start-up

[guest/os/startup.c](../guest/os/startup.c) is reference source for `__osInitialize_common`, runtime `0x80072F40`, size `0x28C`. The host does
its own start-up, so the game does not link it. An interpreter runs it and the ROM words on equal memory.

In order it turns the floating-point unit on, sets bit 3 of the serial chip's command word, copies the exception entry to its four addresses,
empties the caches there, writes translation entry 31 and sets the clock rates.

- `0x8008D080` holds the 64-bit counter rate: 3/4 of the rate in the ROM header, or of the default 62.5 million when the header has none.
- `0x8008D088` holds the video clock for the television type at `0x80000300`: 0 is PAL, 2 is MPAL, anything else NTSC.
- After power-on the 64 bytes at `0x8000031C` are cleared. After a reset they are kept.
- The original calls the compiler's 64-bit multiply and divide. The source writes the calculation, and the test does not log those calls.

Every branch outcome is reached. No original bug was found.

## Threads

[guest/os/threads.c](../guest/os/threads.c) is reference source. The host runs its own threads, so the game does not link it. An interpreter
runs it and the ROM words on equal memory.

| Symbol | Runtime | Size | Purpose |
|---|---|---:|---|
| `osCreateThread` | `0x80073240` | `0x144` | Prepares a stopped thread |
| `osStartThread` | `0x80073390` | `0x150` | Makes a thread ready |
| `osSetThreadPri` | `0x80073670` | `0xE0` | Changes a priority |
| `osGetThreadPri` | `0x8007D950` | `0x18` | Reads a priority |
| `func_8007E260` | `0x8007D660` | `0x40` | Removes a thread from a list |
| `func_80085B10` | `0x80084F10` | `0xF8` | Destroys a thread |

- The thread record is 0x1B0 bytes; [thread.h](../guest/os/thread.h) lists it. States are 1 stopped, 2 ready, 4 running and 8 waiting.
- `0x8008D1B8` is the list of ready threads, `0x8008D1C0` the running one and `0x8008D1BC` the list of all threads.
- A thread stopped while it waited goes back to its list when it is started. The first thread of that list becomes ready instead.
- `func_80085B10` ends the running thread without returning.

Every branch outcome is reached. The end record's field for the next thread of all is the word `0x8008D1BC` itself. So destroying a thread that
is not in that list never ends in the original. This is kept, and the test uses a list that ends in 0 for that outcome. The tests use no
priority below 0, because the original's list search would not end either.

## Message queues

[guest/os/messages.c](../guest/os/messages.c) is reference source. The host runs its own queues, so the game does not link it. An interpreter
runs it and the ROM words on equal memory.

| Symbol | Runtime | Size | Purpose |
|---|---|---:|---|
| `osCreateMesgQueue` | `0x80073750` | `0x2C` | Prepares an empty queue |
| `osSetEventMesg` | `0x800740C0` | `0x68` | Links an interrupt to a queue |
| `osRecvMesg` | `0x80074450` | `0x138` | Takes the oldest message |
| `osSendMesg` | `0x80074EE0` | `0x14C` | Adds a message |

- A queue is a ring with two thread lists: those that wait for a message and those that wait for room.
- Both calls return 0, or -1 when they would have to wait and may not. A receive waits for any `wait` but 0. A send waits only for 1.
- A waiting thread checks the queue again when it runs, because another thread can be faster.
- `osSetEventMesg` does not check the event number.

| Branch | Outcome | Why it cannot happen |
|---|---|---|
| `0x80074510`, `0x80074FB0` | not taken | A capacity of 0 traps |
| `0x80074528`, `0x80074FC8` | not taken | The lowest integer divided by -1 traps |

No original bug was found.

## Address translation

[guest/os/tlb.s](../guest/os/tlb.s) is hand-written assembly and matches the ROM byte for byte. The game does not link it.

| Symbol | Runtime | Size | Purpose |
|---|---|---:|---|
| `func_8007DCC0` | `0x8007D0C0` | `0x58` | Writes entry 31 at start-up |
| `func_80074F90` | `0x80074390` | `0xB4` | Writes an entry |
| `func_80080890` | `0x8007FC90` | `0xB8` | Finds the RAM address of a mapped address, or -1 |

- Entry 31 maps `0xC0000000` to physical address `0x80000000`, uncached. Its use is unknown.
- `func_80074F90` takes the index, page mask, address, two RAM addresses and an address space. A value of -1 leaves a page out, or shares the
  entry between all spaces. When both pages are left out the entry is made unusable.

## Cache maintenance

[guest/os/caches.s](../guest/os/caches.s) is hand-written assembly and matches the ROM byte for byte. The game does not link it.

| Symbol | Runtime | Size | Purpose |
|---|---|---:|---|
| `func_80075A60` | `0x80074E60` | `0x74` | Writes a range of the data cache back to RAM |
| `func_80075CD0` | `0x800750D0` | `0xAC` | Drops a range from the data cache |
| `func_8007F2D0` | `0x8007E6D0` | `0x28` | Writes back and drops the whole data cache |
| `func_8007DC40` | `0x8007D040` | `0x74` | Drops a range from the code cache |

- Data lines are 16 bytes and code lines 32 bytes. The caches hold 8 KB and 16 KB.
- A range as large as the cache is handled line by line over the whole cache. Then `func_80075CD0` writes lines back before it drops them.
- `func_80075CD0` writes the first and the last line back when they lie only partly in the range.
- `func_8007F2F0` in the symbol table is the last two instructions of `func_8007F2D0`.

## Cartridge bus

[guest/os/cartridge.c](../guest/os/cartridge.c) is reference source. The host reads the ROM.

| Symbol | Purpose |
|---|---|
| `osPiStartDma` | Fills in a request and sends it to the cartridge thread; priority 1 goes first |
| `func_8007E880` | The thread: takes the bus, starts the transfer, waits for the interrupt, answers |
| `func_8007E570`, `func_8007E650` | Start a transfer, without and with a device record |
| `func_8007DD20` | Reads one ROM word |
| `func_80085FD0`, `func_80086020` | Write and read one word of a device |
| `func_8007E2A0`, `func_8007E390` | Describe the ROM and the disk drive |
| `func_8007FBF0`, `func_8007FAA0` | The thread's queue; puts a message in front |
| `func_8007E4E0`, `func_8007E524` | Take and give back the bus |
| `func_80085F70`, `func_80086070` | Block and allow interrupt sources |
| `func_800860C0` | Lets other threads run |

No caller was found for `func_8007E2A0`, `func_8007E390`, `func_8007E4E0` and `func_8007E524`.

Request kinds are 10 (answer only), 11 and 12 (ROM to RAM, RAM to ROM), 15 and 16 (the same for a device). A device record
has `0x74` bytes: type, four timing values, address range, bus address and a disk transfer. The timing registers are written
only where they differ from the last device of the same range.

A request for the disk drive is done by the drive's interrupt handler, `guest/os/disk_interrupt.c`. Result 29 resets the
drive. Reading two blocks gives two answers, one after each block. The game has no use for this.

### Suspected original faults, kept

- When a transfer cannot start, the thread does not give the bus back.
- A second call of `func_8007E390` in a row links the disk drive to itself.

### Outcomes that cannot happen

| Function | Branch | Outcome | Why |
|---|---|---|---|
| `func_8007FAA0` | `0x8007EF60` | not taken | A queue length of 0 traps |
| `func_8007FAA0` | `0x8007EF78` | not taken | The most negative number divided by -1 traps |

The test gives the thread 12 requests in each case. The receive stand-in then returns to the caller instead.

## Audio library calls the host replaces

`guest/os/audio_player.c` recovers two functions of the audio library. It is reference source and is not linked. The host versions stay
installed (`NATIVE_OVERRIDES` in `scripts/gen_syms_toml.py`).

| Symbol | Runtime | Size | Original | Host version |
|---|---|---:|---|---|
| `func_8007FFF0` | `0x8007F3F0` | `0x50` | Adds an effect or song player to the mixer, due at once. Interrupts are off meanwhile. | `src/libultra_stubs.c`: first turn about 64 ms later; does not touch the interrupt mask |
| `func_80079720` | `0x80078B20` | `0x8` | Returns the song state at `0x2C` | `src/lambo_audio_override.cpp`: delivers waiting messages and yields first, then reads the same word |

- The effect player's setup adds the player before its first event is ready. On the console no audio frame falls between the two. The host's
  scheduler can run one there, so the host puts the first turn off by 64,000 microseconds of samples. If the sample rate is not
  set, it uses 4,096 samples.
- `func_800676B4` waits for the song to stop by reading the state in a loop. The host's threads take turns, so without the yield the loop
  would never let the audio thread run.

The interpreter test runs the ROM words and the compiled source on equal memory. Both functions have no branches. It does not test the
host versions.

## Audio output

[guest/os/audio_device.c](../guest/os/audio_device.c) is reference source. The host plays the samples.

| Symbol | Purpose |
|---|---|
| `osAiSetFrequency` | Sets the sample rate and returns the real one, or -1 below a period of 132 clocks |
| `osAiSetNextBuffer` | Queues a buffer, or returns -1 when two are queued |
| `osAiGetLength` | Bytes still to play |
| `func_80080950` | Two buffers are queued |

The period is the video clock (`0x8008D088`) divided by the rate, rounded. The bit period is a 66th of it, 16 at most.
It is cut to 8 bits before the limit is applied, so very low rates can give a wrong bit period.

When a buffer ends `0x2000` past a multiple of `0x4000`, the next buffer's address is lowered by `0x2000`. This is
probably a way around a hardware fault. The mark for it is at `0x8008D100`. It changes even when the call returns -1, so
a repeated call can use the wrong mark. This is a suspected original fault, kept.

### Outcomes the test does not reach

| Function | Branch | Outcome | Why |
|---|---|---|---|
| `osAiSetFrequency` | `0x80078C64` | not taken | A period of 0 was refused before |
| `osAiSetFrequency` | `0x80078C7C` | not taken | The most negative clock divided by -1 traps |

## Serial transfer

[guest/os/serial_transfer.c](../guest/os/serial_transfer.c) is reference source. The host versions in
`src/libultra_stubs.c` answer the requests and drive the motor.

| Symbol | Purpose |
|---|---|
| `func_8007F780` | Starts a transfer of 64 bytes, or returns -1 while one runs |
| `func_8007AB10`, `func_8007AC78` | Switch the motor of a Rumble Pak off and on |

| Register | Use |
|---|---|
| `0xA4800000` | RAM address |
| `0xA4800004`, `0xA4800010` | A write starts a fetch or a send. The value is the interface's memory, `0x1FC007C0`. |

### Facts

- A buffer to be sent is written back from the data cache before the start. For a fetch, the cache lines are dropped
  just after the start.
- The motor functions send the request that `func_8007AF60` prepared and compare the checksum in the answer: 0 for
  off, `0xEB` for on. Another value gives result 4. An interface error comes first.
- They ignore a busy interface and still wait for two messages.

No branch outcome is unreachable. The test runs the motor functions on the real transfer code, with stand-ins for
the lock, the queue and the caches. It does not prove how the hardware behaves.

## Processor registers

[guest/os/processor.s](../guest/os/processor.s) is hand-written assembly and matches the ROM byte for byte. The game does not link it.

| Symbol | Runtime | Size | Purpose |
|---|---|---:|---|
| `__osSetSR` | `0x8007C660` | `0x10` | Writes Status |
| `func_8007D270` | `0x8007C670` | `0xC` | Reads Status |
| `func_8007D280` | `0x8007C680` | `0x10` | Swaps the floating-point control register |
| `func_80086520` | `0x80085920` | `0xC` | Reads the cycle counter |
| `func_80087680` | `0x80086A80` | `0xC` | Sets the next timer interrupt |

- The recompiler has an empty body for `func_80086520`, so it returns whatever was in the result register. See the video clock page.

## Serial chip memory

[guest/os/serial_registers.c](../guest/os/serial_registers.c) is reference source. The host answers for the chip.

| Symbol | Purpose |
|---|---|
| `func_8007D290` | Reads a word, or returns -1 while a transfer runs |
| `func_8007D2E0` | Writes a word, the same way |
| `func_80085260` | Tells whether a transfer runs |

No branch outcome is unreachable.

## Exceptions and thread switches

[guest/os/exceptions.s](../guest/os/exceptions.s) is hand-written assembly and matches the ROM byte for byte. The game does not link it.

| Symbol | Runtime | Size | Purpose |
|---|---|---:|---|
| `func_8007D330` | `0x8007C730` | `0x62C` | Exception entry, dispatch and event posting |
| `func_8007D95C` | `0x8007CD5C` | `0x100` | The running thread waits in a list |
| `func_8007DA5C` | `0x8007CE5C` | `0x48` | Adds a thread to a list by priority |
| `func_8007DAA4` | `0x8007CEA4` | `0x10` | Takes the first thread of a list |
| `func_8007DAB4` | `0x8007CEB4` | `0x184` | Runs the first ready thread |

- The first 16 bytes are the code that start-up copies to `0x80000000`, `0x80000080`, `0x80000100` and `0x80000180`. It jumps to the handler at `0x8007C740`.
- The symbol table also names `func_8007D440`, `func_8007D4E0`, `func_8007D500`, `func_8007D520`, `func_8007D660`, `func_8007D890`, `func_8007D950`
  and `func_8007DA50`. They are not entries. No jump, call or address word in the program refers to the first, second and fifth of them.
  They fall in the middle of a constant, a register save or a delay slot. `func_8007D874` is a real routine inside the handler.
- The handler saves the thread, posts one event per pending interrupt and runs the first ready thread. An interrupted thread goes on unless a
  ready thread has a higher priority, so threads of equal priority do not take turns.
- Two byte and word tables at `0x8008F010` and `0x8008F030` pick the handler of the highest pending line. The timer comes first, then lines 6
  and 5 (ignored), the reset button, the cartridge, the RCP, and the software interrupts 2 and 1.
- An RCP interrupt is ended at its device. The order is RSP, video, audio, serial, cartridge transfer, display processor.
- An event is `{queue, message}` at `0x8011C5B0`. A full queue loses the message.
- The cartridge line can have a hook at `0x8008D124`. A nonzero result skips the event.
- The first reset interrupt is posted; later ones are only masked.
- The first floating-point instruction of a thread turns the unit on for that thread. Floating-point registers are only saved for such threads.
- A break makes event 10. Any other exception stops the thread, puts it in `0x8008D1C4` and makes event 12.
- A thread whose function returns reaches `0x8007D030`, which destroys it.

Thread lists end in the record at `0x8008D1B0` with priority -1. A thread with a priority below 0 would make the search run past it.

## Memory clear and copy

[guest/os/memory_blocks.s](../guest/os/memory_blocks.s) is assembly and equals the ROM byte for byte.

| Symbol | Purpose |
|---|---|
| `func_8007E040` | Clears memory: up to a word, then 32, 4 and 1 bytes at a time |
| `func_80086540` | Copies memory. Blocks may overlap: it copies downwards when the target lies inside the source |

`func_80086540` has four instructions that never run. The assembler left them behind when it filled delay slots.

## Interrupt masks

[guest/os/interrupts.s](../guest/os/interrupts.s) is hand-written assembly and matches the ROM byte for byte. The game does not link it.

| Symbol | Runtime | Size | Purpose |
|---|---|---:|---|
| `func_8007E0E0` | `0x8007D4E0` | `0x20` | Turns interrupts off, returns the old enable bit |
| `func_8007E100` | `0x8007D500` | `0x1C` | Puts that bit back |
| `osSetIntMask` | `0x8007E4E0` | `0xA0` | Sets the interrupt mask, returns the old one |

- A mask holds Status bits 0 and 8 to 15, and six RCP sources in bits 16 to 21.
- The word at `0x8008D090` is what the whole system allows, `0x003FFF01` in the ROM. A source it leaves out stays off in the hardware but is reported as on.
- The table at `0x8008F080` holds the RCP register value for each of the 64 source sets.

## Video output

[guest/os/video.c](../guest/os/video.c) is reference source. The host shows the frames.

| Symbol | Purpose |
|---|---|
| `__osViInit` | Clears both states, picks the console's mode, blanks the screen |
| `osViSetEvent` | Names the queue, the message and the number of retraces between two messages |
| `func_80085C10` | Each retrace: writes 13 registers for the next state, then exchanges the two states |

The two states of `0x30` bytes are at `0x8008D140`. A mode has `0x50` bytes: common register values, then five for
each field. `__osViInit` uses the modes at `0x8008D4E0` (PAL), `0x8008D530` (MPAL) and `0x8008D580` (any other value).
Bits of the first halfword say what differs from the mode: `0x02` horizontal scale, `0x04` vertical factor, `0x20` black,
`0x40` repeats one row, `0x80` does so with a row offset. `0x10` is set with a new frame buffer and read by no function here.

The horizontal scale is combined with the bits already in the state.

### Outcomes the test does not reach

| Branch | Outcome | Why |
|---|---|---|
| `0x800850DC` | not taken | It tests the sign of a number that has 12 bits. |

## RSP tasks and RDP lists

[guest/os/graphics_task.c](../guest/os/graphics_task.c) is reference source. The host runs the tasks. The callers are in
`guest/task_scheduler.c`.

| Symbol | Purpose |
|---|---|
| `func_8007F300` | Copies a task to `0x8011DC90` with physical addresses |
| `osSpTaskLoad` | Copies the task to the end of the RSP's data memory and the boot code to its program memory |
| `osSpTaskStartGo` | Runs the RSP |
| `osSpTaskYield` | Raises signal 0, which asks the task to stop |
| `osSpTaskYielded` | Tells whether signal 1 is set, and marks the task to be resumed |
| `func_8007F5F0` | Gives the RDP a list in RAM |
| `func_80086530`, `func_80086850` | Read and write the RSP status |
| `func_80086860` | Sets the program counter of a halted RSP |
| `func_800868A0` | Starts a transfer between RAM and RSP |
| `func_80086930`, `func_80086960` | RSP and RDP transfer busy |

A resumed task takes its data from the yield buffer. If flag 4 is set, the address of its program is read from offset
`0xBFC` of that buffer, past the data cache. `osSpTaskYielded` also clears flag 2; its meaning is unknown.
`func_8007F5F0` takes a 64-bit size and uses the low word. No branch outcome is unreachable.

## Timers

[guest/os/timers.c](../guest/os/timers.c) is reference source. The host runs its own timers, so the game does not link it. An interpreter runs
it and the ROM words on equal memory.

| Symbol | Runtime | Size | Purpose |
|---|---|---:|---|
| `osSetTimer` | `0x80082420` | `0xD4` | Starts a timer |
| `func_8008619C` | `0x8008559C` | `0x178` | Handles a timer interrupt |
| `func_80086314` | `0x80085714` | `0x74` | Sets the next timer interrupt |
| `func_80086388` | `0x80085788` | `0x188` | Adds a timer to the list |

- Timers form a ring around the record that `0x8008D5D0` points to (`0x8011EEA0`). Each one holds the wait after the timer before it.
- `0x8011EED0` holds the counter value at which the first timer's wait began.
- A timer without a delay first waits for its interval. An interval of 0 means once.
- A full queue loses the message.

Suspected original bug, kept: `osSetTimer` does not take off the time that the first timer has already waited. A new first timer makes the
later ones late by that time. Any other new timer comes early by it.

| Branch | Outcome | Why it cannot happen |
|---|---|---|
| `0x80085624` | taken | It asks whether an unsigned number is below 0 |

## Disk drive interrupts

[guest/os/disk_interrupt.c](../guest/os/disk_interrupt.c) is reference source. It drives the registers at `0xA5000508` and `0xA5000510` of the
console's disk drive. It has nothing to do with faults or a debugger. No code that was found installs the handler, so the game does not run it.
An interpreter runs it and the ROM words on equal memory and device values.

| Symbol | Runtime | Size | Purpose |
|---|---|---:|---|
| `func_80085290` | `0x80084690` | `0x6A4` | Handles one interrupt of a transfer |
| `func_80085934` | `0x80084D34` | `0xE8` | Stops a transfer |
| `func_80085A1C` | `0x80084E1C` | `0xEC` | Posts event 8, the end of a transfer |

- `0x8011CA44` points to the drive's record. The transfer state is at offset `0x14` of it, with two block records.
- A block has 85 sectors. A read also fetches four correction sectors, and accepts up to four bad sectors.
- A two-block read starts the second block before the first one is reported.
- Result codes seen: 0 done, 4 bad command, 22 not finished, 23 too many bad sectors, 24 wrong sector number, 29 bus busy. The names of the
  codes, of the modes and of the status bits are read from how the code uses them, not from documentation.

| Branch | Outcome | Why it cannot happen |
|---|---|---|
| `0x80084E94` | not taken | A capacity of 0 traps |
| `0x80084EAC` | not taken | The lowest integer divided by -1 traps |

Suspected original bug, kept: when the correction sectors arrive at the wrong sector number, the transfer is stopped with result 24, but the code
goes on. It replaces the result and starts one more copy.
