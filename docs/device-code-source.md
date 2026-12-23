# Recovered device managers and task scheduler

Status: **behavioral source**. The game links this source instead of the recompiled original.
The threads and queues between the game and the console devices. The code that touches the devices is in the [system library](system-library-source.md).

## Proof

`tests/test_<unit>_parity.cpp` runs each compiled function and its ROM original on the same memory. It compares every
ordered service call, all RAM outside the stack, and the result. Both outcomes of every original branch must occur, except those
listed here as impossible. [The race core page](race-core-source.md) describes the method and its limits. The comparison is not a
driving test. `tests/recovered_bodies.json` records the measured boundaries, and `tests/test_recovered_evidence.py` measures them again.

## Video settings and the clock

[guest/video_clock.c](../guest/video_clock.c) holds three library functions that only touch RAM. The game runs this source.

| Symbol | Runtime | Size | Purpose |
|---|---|---:|---|
| `func_80073DD0` | `0x800731D0` | `0x70` | Blanks or shows the picture |
| `func_80075C60` | `0x80075060` | `0x68` | Sets the video mode |
| `func_80082F90` | `0x80082390` | `0x84` | Reads the 64-bit clock |

- `0x8008D1A4` points to the state of the next video frame. Its first half word lists the changes: `0x01` is the mode and `0x20` a black picture.
- `func_80073DD0` looks only at the low byte of its argument.
- `func_80075C60` replaces the list of changes, so a black picture ends with a mode change. It also copies the mode's second word.
- The clock is the 64-bit total at `0x8011EEC0` plus the counter's advance since `0x8011EEC8`. All three are read with interrupts off. The test
  changes them as soon as interrupts are back.
- In the port, the counter function `func_80086520` has an empty body, so the clock gets the result of the call before it, 0 or 1. The original and
  this source behave the same way there. The compiled source leaves that result register alone between the two calls.

Every branch outcome is reached. No original bug was found.

## Device managers

[guest/device_managers.c](../guest/device_managers.c) starts the cartridge and video threads, runs the video thread and
keeps the state the game reads and sets. It touches no device register. The register code is reference source:
`guest/os/video.c` and `guest/os/cartridge.c`.

| Symbol | Purpose |
|---|---|
| `func_800740E0` | Starts the cartridge thread, once |
| `func_8007E490` | Creates the queue whose one message means "the bus is free" |
| `func_8007ED10` | Starts the video thread, once |
| `func_8007EE98` | The video thread: shows the next frame, tells the client, keeps the clock, runs the timers |
| `func_8007F200`, `func_8007F240` | Frame buffer on the screen, and for the next retrace |
| `func_8007F280` | Sets the next frame buffer |
| `func_80079950` | Physical address; other than direct addresses go to the translation table |
| `func_80086110` | Resets the clock and the ring of timers |
| `func_80086510` | Video state on the screen |

| Address | Owner and meaning |
|---|---|
| `0x8008D0A0`, `0x8008D1E0` | Cartridge and video manager: started, thread, commands, events, bus queue, two transfer functions |
| `0x8008D1D0` | The bus queue exists; the queue is at `0x8011CA58` |
| `0x8008D1A0`, `0x8008D1A4` | Pointers to the two video states |
| `0x8011DC50`, `0x8011DC68` | Retrace (13) and counter (14) messages |
| `0x8011DC80` | Retraces left until the client's next message |
| `0x8011EEC0`, `0x8011EEC8`, `0x8011EECC` | 64-bit clock, counter at the last retrace, retraces since the start |

Both starters give their caller the new thread's priority until it is ready. The cartridge thread has no use for the
message value `0x22222222` of its interrupt. In the port both threads start and then wait: the host does the transfers
and the retraces.

### Outcomes that cannot happen

| Branch | Outcome | Why |
|---|---|---|
| `0x8007E38C` | not taken | It tests a local variable of `func_8007EE98` that is only ever set to 0. |

The code behind that branch would set the clock from the counter. The source leaves it out.

The test runs the video thread for 40 messages in each case and leaves it with a jump out of the receive stand-in.

## Task scheduler

[guest/task_scheduler.c](../guest/task_scheduler.c) is the thread that shares the RSP and the RDP between graphics
and audio tasks and passes on the retraces. The boot code starts it.

| Symbol | Purpose |
|---|---|
| `func_80074380` | Returns a graphics task if it may start: the shown and the next frame buffer must be the same |
| `func_800743D0` | Starts the picked tasks (arguments in `s0`, `s1`, `s3`) |
| `func_80074470` | Picks tasks for the free processors |
| `func_80074654` | Answers the client of a finished task and shows its frame (argument in `s0`) |
| `func_80074704` | Retrace: takes new tasks, starts or yields, tells the clients (argument in `s4`) |
| `func_80074884` | The thread |
| `func_80074AB0` | Returns the queue that clients send tasks to |
| `func_80074AB8`, `func_80074B40` | Remove and add a client |
| `func_80074B90` | Prepares the record and starts the thread |

### Data

The scheduler record is `0x284` bytes; the game keeps it at `0x80098F08`.

| Offset | Meaning |
|---|---|
| `0x00`, `0x20` | Messages to the clients: 1 = retrace, 4 = reset button. A client receives the address |
| `0x40`, `0x78` | Queues of 8: events, and tasks from the clients |
| `0xB0` | The thread, id 4 |
| `0x260` | Clients: next, queue |
| `0x264..0x270` | First audio, first graphics, last audio, last graphics task |
| `0x274`, `0x278` | Task on the RSP, task on the RDP |
| `0x27C`, `0x280` | Retraces; an audio task waits |

A task has its state at `+4` and its flags at `+8`. Flag bits 0 to 2 are the kind: bit 0 needs the RDP, bit 1 the RSP.
Kind 3 uses both at once. Kinds 2, 6 and 7 use one after the other. Kinds 0, 1, 4 and 5 never start.
Flag `0x10` puts a graphics task before a waiting audio task. `0x20` and `0x40` together show the frame when the task ends.
State bit `0x10` means a yield was asked for, `0x20` that it happened.

### Facts

- New tasks are taken only at a retrace, although they may arrive earlier.
- An audio task interrupts a graphics task. At the retrace the scheduler asks the RSP to yield. The RSP interrupt that follows
  starts the audio task. The graphics task goes back to the head of its list.
- The screen stays black until the first complete frame: `0x8008D0D8` is 1 in the ROM.
- `0x8008D0D0` and `0x8008D0D4` are set to 1 and 0 when a list goes to the RDP. A search for direct addresses found no reader.
- The game's own clients use kind 3 with flags `0x60` (99) for graphics.

Three functions take their arguments in saved registers, which the original compiler chose for them. The source keeps an
entry with that contract for each. Its own code calls the C bodies behind them, so in the game nothing calls those entries.

### Suspected original faults, kept

- `func_80074AB8` reads the head of the client list before it turns interrupts off.
- A kind 3 task with flag `0x10` stays in the list when it starts ahead of audio. If it then yields, it is linked to itself.

### Save states

A save state replaces all guest RAM, also this thread's stack, but not the work that the RSP and the RDP are doing.
The port handles three results:

- The state may come from another build with another stack layout. So the thread keeps nothing on its stack across the
  wait. The test fills that stack with noise at every wait.
- A processor may report when the restored scheduler has no task. The original then uses address 0, which crashed the
  port. The source ignores the report.
- The restored scheduler may wait for a task that this process never started. Then the picture freezes. The loader in
  `src/lambo_savestate.c` sends the missing report.

The test runs the thread for 40 messages in each case and leaves it with a jump out of the receive stand-in. No branch
outcome is unreachable.

## USA controller polling

Source: `guest/pad_reading.c`. The game asks the controller hardware for all pads in one
transfer, and later unpacks the answer.

### What it does

- `func_80074E9C`: fills the 64-byte block with one request for each port.
- `func_80074D30`: takes the hardware, sends the block unless it was the last request sent,
  starts the read of the answer and gives the hardware back. It returns the result of the
  read.
- `func_80074DF4`: copies buttons, stick and error bits of each port out of the block. A
  port with an error keeps its older buttons and stick.

### Data

| Address | Meaning |
|---|---|
| `0x8011C640` | The block, 64 bytes, for requests and answers |
| `0x8011C680` | Kind of the last request sent |
| `0x8011C681` | Number of ports |

All branch outcomes are reached. The transfer itself, `func_8007F780`, belongs to
another unit. The test answers for it.

## Serial ports

[guest/serial_ports.c](../guest/serial_ports.c) holds ten functions: the lock around serial transfers, the
power-on query of the four ports and the query for accessories. The transfer itself, `func_8007F780`, is a host
function in the port. Its ROM version is in [the system library source](system-library-source.md).

| Symbol | Purpose |
|---|---|
| `func_8007F6C0`, `func_8007F710`, `func_8007F754` | Makes, takes and gives back the lock |
| `func_8007A170` | Starts the ports once and asks what is connected |
| `func_8007A438`, `func_8007A368` | Stages that query and reads its answers |
| `func_8007A530` | Finds the ports with an accessory, one bit each |
| `func_8007A6D0`, `func_8007A7CC` | The same as the pair above, in the accessory buffer |
| `func_80083100` | Asks for the accessory of one port |

### Data

| Address | Meaning |
|---|---|
| `0x8008D110` | Ports started |
| `0x8008D200` | Lock made |
| `0x8011C640`, `0x8011C6D0` | 64-byte transfer buffers for the pads and the accessories |
| `0x8011C680` | Last request in the accessory buffer: 0 status, 2 Pak read, 3 Pak write |
| `0x8011C681` | Number of ports, 4 |
| `0x8011C6A8` | Timer queue |
| `0x8011DCD8` | Lock queue |

### Facts

- The first query waits until half a second after power-on.
- The answers replace the requests in the buffer. The interface puts its errors in the top two bits of the answer
  size. 8 means that nothing answered.
- `func_80083100` returns 0 for an accessory, 1 for none, 2 for a new one and 4 for an address error.

No branch outcome is unreachable.

### Suspected original bugs, kept

- `func_8007A530` asks again until every port reports an address error. With normal pads it always asks three times.
- `func_80083100` looks at the accessory bits before the error. For a silent port nothing sets those bits, so it
  judges what was on the stack. `func_8007A530` reads the same unset bits when it decides whether to ask again. The
  test gives both versions the same stack contents.
