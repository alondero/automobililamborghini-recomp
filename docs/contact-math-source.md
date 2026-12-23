# Recovered contact math

Status: **behavioral source**. The game links this source instead of the recompiled original.
The search, response and vector math behind car contact. [Race helpers](race-helpers-source.md) covers the contact solver that calls it.

## Proof

`tests/test_<unit>_parity.cpp` runs each compiled function and its ROM original on the same memory. It compares every
ordered service call, all RAM outside the stack, and the result. Both outcomes of every original branch must occur, except those
listed here as impossible. [The race core page](race-core-source.md) describes the method and its limits. The comparison is not a
driving test. `tests/recovered_bodies.json` records the measured boundaries, and `tests/test_recovered_evidence.py` measures them again.

## Contact search

Source: `guest/contact_search.c`. Runtime `0x8005DA60..0x8005DFF4`,
`0x8005EC1C..0x8005F348`, `0x8005F864..0x800601E4`, `0x80063D80..0x800641E0` and
`0x80064B10..0x80064BCC`.

`func_8005E660` runs once an update. It clears every push, finds the cars that overlap,
turns cars that were hit, and calls the solver.

The unit owns the contact list at `0x800CF638` (24 records of 28 bytes), its count at
`0x800CF8D8`, the group at `0x800CF8E0` and the group size at `0x800CF630`. It also owns
these body fields:

| Offset | Field |
| --- | --- |
| `0xAC` | float, updates until a hit car turns; set to 3 by a contact |
| `0xA4` | 2 after a contact with a car; 0 when the turn is done |
| `0xBC` | mark of the group walks |
| `0xC8` | mode, always 0 |
| `0xCC` | way the last hit turned the car |

- **Overlap.** Two cars are tested when the distance between them is less than the sum of
  their radii, and their heights differ by less than 100. They overlap when a corner of
  one is inside all four sides of the other. Two boxes that cross without a corner inside
  are missed.
- **Kinds.** A contact is a pair (2). It becomes part of a group (4) when one of its cars
  has another contact. The mark spreads to all linked contacts.
- **Group list.** The walk starts at one car and lists every car it reaches. It also sets
  the kind of the contacts on the way; the solver passes 0, so a group is solved once.
- **Turn.** Three updates after its last contact a car turns to its course, forwards or
  backwards, whichever is nearer. When the hit turned it the other way, it goes that way.

### Original bugs that are kept

- The two cars of a contact set its kind one after the other. When only the first car
  has another contact, the second one resets the kind from 4 to 2.
- When the list is full, the search ends at once. It does not write the new count, so the
  solver uses the count of an earlier update. It also leaves the group marks as they are.

### Outcomes that cannot happen

- 15 in the walks (`8005EC98`, `8005ECB0`, `8005ED84`, `8005EDB4`, `8005EE4C`,
  `8005EE7C`, `8005EEEC`, `8005EF04`, `8005F0D4`, `8005F104`, `8005F2B0`, `8005F2E0`):
  the original repeats a walk while it returns something other than 0. Both walks end
  with a constant 0. For the first test of each pair one outcome is impossible, and the
  test at the end of the loop never runs.
- `8005F908` taken: the inner loop over pairs always has a car, because the outer loop
  stops before the last one.
- `8005FF14` not taken, `80060118` and `80060184` both ways: a second loop would add
  contacts between a car and a wall (kind 1, or 5 in a group). Its test was replaced by a
  constant 0. The source leaves this loop out.

What the wall test did, and what modes 1 to 3 were for, is unknown.

## Contact response

Source: `guest/contact_response.c`. Runtime `0x8005DFF4..0x8005E104`,
`0x8005E2A0..0x8005EC1C`, `0x80061C54..0x800620FC`, `0x80062E60..0x80062EE8` and
`0x80063158..0x800631F8`.

What a contact does to one car or to a pair. The contact solver calls it. The unit owns
the spin at offset `0xCC` of a body: the way the last hit turns the car (-1, 0 or 1).

- **Approach test.** Two cars approach when their relative speed points against the line
  between them, or against the side that was hit. For a group only the side counts, and
  a speed of 0 counts as approaching.
- **Side that was hit.** It belongs to the car that did not strike. It is the side that
  points most along the line between the cars.
- **New velocities.** Momentum is kept and 0.3 of the approach speed is given back:
  `first = (v1 (m1 - 0.3 m2) + v2 1.3 m2) / (m1 + m2)`, and the same for the second car
  with the masses exchanged.
- **Spin.** A hit turns the car only when the lever between the car's middle and the
  contact is not in line with the new velocity, and the car did not drive into the
  contact within about 26.6 degrees of straight ahead (cosine 0.894).
- A velocity part below 0.01 becomes 0 when a length is split along a heading.

Offset `0xC8` of a body is a mode. The spin is found only in mode 0, and no code in this
range sets another one.

Every branch outcome is reached.

## Contact group equations

Source: `guest/contact_group.c`. Runtime `0x8005E104..0x8005E2A0`,
`0x8005F348..0x8005F864`, `0x800620FC..0x80062E60`, `0x80062EE8..0x80063158` and
`0x80063694..0x80063D80`.

New velocities for three or more cars that touch at once. The solver calls it once for
each axis. A matrix row has 24 floats. The unit owns no data; it marks cars at offset
`0xBC` of a body.

- **System.** The first row holds the masses and its right side is the momentum. Row i is
  "speed of car i minus speed of car 0". Its right side is 0.6 of the difference the
  other way round before the hit, so the cars part with 0.6 of their speed.
- **Held group.** A group with a car at a wall gets one more member of mass 100000. Its
  speed is the group's mean velocity along the wall contact. The factor is 0.3.
- **Solution.** Cramer's rule, with determinants by elimination. When the determinant is
  below 0.01 nothing is written, so the caller uses what was on its stack.
- **Restore.** A walk over the contacts marks the cars that the new velocities part from
  a neighbor. The other cars keep the velocity they had.

The held group never happens in the game. It needs a contact between a car and itself,
and the contact search never adds one. That such a contact stands for a wall is a reading
of the code: the car has mark 1 instead of 2, and the thing it touches is very heavy.

`func_8005FF48` returns nothing defined for a car outside the group. The group always
holds every car its contacts name, so this does not happen; the source returns 0.

### Outcomes that cannot happen

- Nine in the walks (`8005F3DC`, `8005F40C`, `8005F5EC`, `8005F638`, `8005F7D8`,
  `8005F824`): the original repeats a walk while it returns something other than 0, and
  the walk always returns 0.
- `800621FC`, `80062B80`, `800636C4`, `8006377C` and `8006378C` taken: an inner loop has
  the same limit as the loop around it, so it always has a pass.
- `800639B4`, `80063AFC` and `80063C34` taken: the loop starts at the pivot column, which
  is below the limit. `80063A40` taken: the search starts at most at the row in work.
- `800622F0`, `80062504`, `8006271C` and `80062930` taken: a held group without cars. A
  contact always gives at least one car, and an empty group would divide 0 by 0.

## Contact vector helpers

Source: `guest/contact_vectors.c`. Runtime `0x800631F8..0x80063694` and
`0x800641E0..0x800642EC`.

Small vector functions of the car contact step. A vector is three floats in z, x, y
order. Cars collide in the ground plane, so sums and differences set y to 0. The unit
owns no data. It reads three limits at `0x8008E810`, `0x8008E818` and `0x8008E820`,
all 0.01.

- The cross product returns 0 when its length is below 0.01.
- The dot product returns 0 when its size is below 0.01.
- Making a vector one unit long gives 0 when its length is not above 0.01.
- A returned vector goes through a pointer in the first argument. The function also
  returns that pointer.

Nothing in the game calls `func_80063E68` (sum), `func_80063ED8` (difference of two
vectors in memory), `func_80064128` (copy) or `func_80064DE0` (distance to the farthest
corner). The last one looks like an older way to set a car's radius, which is a
constant 300 now. That purpose is a guess.

Every branch outcome is reached.

## Contact angle helpers

Source: `guest/contact_angles.c`. Runtime `0x800642EC..0x80064B10`.

Scalar functions of the car contact step: absolute value, sign copy, remainder, double
factorial, and an arc tangent of two arguments built from power series. Angles are in
radians. The unit owns no data. Its limits are at `0x8008E850..0x8008E890`.

`func_80064FA8` gives the angle of a direction from the z axis, from -pi to pi. The size
of x / z picks the series:

| x / z | Method |
| --- | --- |
| below 0.333819 | arc tangent, 5 terms |
| below 1.061174 | arc sine, 10 terms |
| above | arc cosine, 10 terms |

It returns 0 when x^2 + z^2 is not above 0.001, and a quarter turn when z is not above
0.001 in size. The absolute value and the sign copy test for "below 0", so -0 counts as
positive.

`func_80064EEC` returns 0 for every value up to 2, not only for multiples of the step.
Its one caller is the wall loop that never adds a contact (see the contact search), so
the game never runs it. Nothing calls `func_800653C0` (tangent).

`func_80064F64` has 8 bytes of dead code at its end, a branch and its delay slot that no
path reaches. Its size is `0x3C` with them, as in `lamborghini.syms.toml`.

Every branch outcome is reached.
