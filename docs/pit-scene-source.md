# Recovered pit scene

Status: **behavioral source**. The game links this source instead of the recompiled original.
The scene and gauges of a pit stop. The pit-stop rules are in `guest/pit_stop.c`.

## Proof

`tests/test_<unit>_parity.cpp` runs each compiled function and its ROM original on the same memory. It compares every
ordered service call, all RAM outside the stack, and the result. Both outcomes of every original branch must occur, except those
listed here as impossible. [The race core page](race-core-source.md) describes the method and its limits. The comparison is not a
driving test. `tests/recovered_bodies.json` records the measured boundaries, and `tests/test_recovered_evidence.py` measures them again.

## Pit scene

`guest/pit_scene.c` holds nine functions. They place the pit scene, pass the pads to the pit stop and draw
every animated figure. All run on the game thread.

| Symbol | Runtime | Size | Purpose |
|---|---|---:|---|
| `func_80071148` | `0x80070548` | `0x570` | Places the scene and turns it, then draws one player's pit |
| `func_800716B8` | `0x80070AB8` | `0x128` | One frame of one player's pit |
| `func_80070FF8` | `0x800703F8` | `0x150` | The figure that lifts the car |
| `func_8006CA74` | `0x8006BE74` | `0x454` | Refuelling: two figures and a fixed model |
| `func_8006CEC8` | `0x8006C2C8` | `0x7F8` | Crew of a front wheel |
| `func_8006DA84` | `0x8006CE84` | `0x7E8` | Crew of a rear wheel |
| `func_8006E630` | `0x8006DA30` | `0x338` | Crew member and object, one player only |
| `func_8006E968` | `0x8006DD68` | `0x2FC` | Crew member and object, one player only |
| `func_80072EF8` | `0x800722F8` | `0xB3C` | Product of two fixed-point matrices |

### Figures

The original repeats the same call to `func_80071A10` 23 times with other addresses. The source keeps them
in a table. Every address step follows from the number of joints and key frames:

- A joint has three matrices of 64 bytes for each of the two frame buffers.
- The pose has one matrix for each joint. The refuelling figures step two saved poses for each player, the others one.
- A script has 24 bytes for each key frame, and an actor has 24 bytes.
- Joints, meshes and turns are shared by the players.

A crew member has 15 joints. Each wheel has one member and three objects, with other scripts for each side of the car.
The hose has 12 joints. `pit_stop.c` advances the hose and its figure as animations b and a.
Places of the refuelling and single-player figures are floats at `0x8020FBEC` to `0x8020FC18`.
`func_8006E968` puts both its figures at the origin.

### Frame

- With the pause menu closed, the frame calls `func_8006B470` with the stick, the buttons and the buttons of the frame before
  (`0x80229C9C`). It stores the buttons as they are after the call.
- The byte at `0x8020FBCC`, which restarts all scripts, is cleared after all figures are drawn.
- The scene position arrives in hundredths of a unit. The heading arrives as a sine and a cosine.
- The heading matrix leaves its numbers in the fixed-point scratch at `0x800CE7AE` to `0x800CE800`, as in the scene builder.
- The matrix product converts with 1.5259e-05, not exactly 1/65536. This is 0.0014% too large, so each product grows by about 0.0028%.
  The target may be one of the two sources.

### Limits

Two outcomes in `func_80072EF8` cannot happen: the taken outcomes of `0x80072A10` and `0x80072DAC`.
They skip a loop when 0 is not below 4 or 16.
What each object is, and which tool a member holds, is not known. The names hose, man and lift are readings of the callers.
The figures other than the two at refuelling step only one saved pose for each player, while `func_80071A10` can use two.
A script of player 0 that saves a pose would write into the loop pose of player 1. No check was made whether any script does.

## Pit gauges

`guest/pit_gauges.c` holds three functions that draw the gauges over the pit scene. They run on the game thread.

| Symbol | Runtime | Size | Purpose |
|---|---|---:|---|
| `func_800717E0` | `0x80070BE0` | `0x22C` | Draws the gauge of the current stage |
| `func_8006FC68` | `0x8006F068` | `0x11E0` | Fuel gauge |
| `func_8006EC64` | `0x8006E064` | `0x1004` | Tire gauge |

- Stages 1 and 2 show the fuel gauge. Stage 3 shows the tire gauge. The stage is left in the scratch at `0x80098830`.
- One player has the fuel gauge at (32, 150) and the tire gauge at (220, 150). With two players one coordinate comes from
  the tables at `0x8020FB18` to `0x8020FB34`, chosen by the screen layout.
- Each gauge is a translucent square of 64 by 64 pixels with pictures on it. Position and size of a picture give all of its load
  commands: block length, row step, line length and wrap sizes. The source computes them, and the test checks every word.
- The fuel panel stores its left half and mirrors it.
- The pressure scale has 70 rows, and 46 are shown. It slides with the highest safe pressure. The mark is hidden on odd ticks of a spill.
- The fuel bar shows one pixel for each 64 units of fuel.
- The four tire bars at `0x8020FB40` hold the empty pixels above each bar, 0 to 46. A bar rises by two when it is at or under its
  target, and sinks by one when it is over it. The target is 46 pixels for 16 turns. The bar of a fitted tire fills up by two.
  The gauge moves the bars itself, so they move only while it is drawn.

Every branch outcome is reached. No original bug was found. The meaning of the small label pictures was not checked.
