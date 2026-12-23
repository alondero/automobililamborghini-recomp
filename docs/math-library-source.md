# Recovered math library

Status: **behavioral source**. The game links this source instead of the recompiled original.
Matrices, trigonometry and 64-bit integers.

## Proof

`tests/test_<unit>_parity.cpp` runs each compiled function and its ROM original on the same memory. It compares every
ordered service call, all RAM outside the stack, and the result. Both outcomes of every original branch must occur, except those
listed here as impossible. [The race core page](race-core-source.md) describes the method and its limits. The comparison is not a
driving test. `tests/recovered_bodies.json` records the measured boundaries, and `tests/test_recovered_evidence.py` measures them again.

## USA matrix math

Source: `guest/matrix_math.c`. Builds the 4 by 4 matrices of the race and the menus.

### What it does

| Kind | Float version | Fixed-point version |
|---|---|---|
| Identity | `func_8007F930` | `func_8007F9B8` |
| Scale | `func_80075190` | `func_800751E4` |
| Move | `func_80075230` | `func_80075278` |
| Turn about an axis, in degrees | `func_80075E90` | `func_80076024` |
| Perspective view | `func_800752D0` | `func_80075500` |
| Parallel view | `func_80075560` | `func_800756B4` |
| View from a point to a point | `func_80076080` | `func_80076338` |
| The same view with two lights | `func_800763B0` | `func_800767F0` |

- `func_8007F830` and `func_8007F9E8` convert between the two forms. A fixed-point matrix
  has 16.16 elements. All integer halves come first, then all fractions.
- `func_80073A34` turns a list of turns into a list of matrices.
- The view looks along negative z. The two lights hold its right and up directions, scaled
  to 127 and limited there. The microcode uses them for reflections.

### Data

`0x8011C630` holds the factor from degrees to radians. Every turn writes it again.

### Unreachable outcomes

- `func_800752D0`: `0x800747B0` taken leaves the unrolled loop before its second pass. The
  loop always has more. `0x8007487C` not taken, `0x800748AC` both ways and `0x800748D4`
  taken belong to the conversion of numbers from 2^31. The value there is below 65536.
- `func_80075560`: `0x80074A3C` taken is the same early end of a fixed loop.
- `func_8007F830`: `0x8007EC6C` and `0x8007ECCC` taken are the early ends of its two fixed
  loops.

### Original behavior kept on purpose

- A view from a point to itself, or straight along its up direction, divides by zero. There
  is no check. The test does not use such views.
- The view functions change their own stack copy of the up direction. That memory is not
  compared.

## USA float math

Source: `guest/float_math.c`. These functions work on single-precision numbers. The race,
menu and matrix code calls them.

### What it does

- `func_80075720`: square root, one hardware instruction.
- `func_80075730`: sine of an angle in radians.
- `func_800758F0`: cosine of an angle in radians.
- `func_80075C30`: the next random number.
- `func_8007FC20`: scales a vector to length 1.

Sine and cosine first remove whole half turns, then use a series up to x^9 in double
precision. Pi is stored in two parts so that the removal stays exact.

| Input | Sine | Cosine |
|---|---|---|
| Below 2^-12 in size | the angle itself | 1 |
| 2^28 or larger, also infinity | 0 | 0 |
| Not a number | the constant at `0x8008F100` | the same |

The test compares every result bit for bit, special values included.

### Data

| Address | Meaning |
|---|---|
| `0x8008D0E0` | Random number state |
| `0x8008ECB0`, `0x8008ED00` | Constants of the sine and of the cosine |
| `0x8008F100` | The "not a number" result, `0x7F810000` |

### Unreachable outcome

`0x80074D64` taken, in the cosine: it rounds a negative number. The angle has lost its
sign before, so the number is never negative.

### Notes

- The recompiler takes `x != x` for false. So the recovered code finds "not a number" from
  the bits. The original compares for equality, which works.
- A zero vector gives "not a number" in `func_8007FC20`. That input, and "not a number" in
  the square root, stop the recompiled original with an assertion. They are not compared.

## USA 64-bit integer helpers

Source: `guest/wide_integers.c`. The game's compiler called these for operations on 64-bit
numbers. A number travels in two registers, high word first.

### What it does

| Function | Operation |
|---|---|
| `func_8007DD80`, `func_8007E014`, `func_8007DE24` | Shift right, signed shift right, shift left |
| `func_8007DEE8` | Product |
| `func_8007DDE8`, `func_8007DE8C` | Quotient, signed quotient |
| `func_8007DDAC`, `func_8007DE50` | Remainder. Two identical copies |
| `func_8007DF78` | Signed remainder with the sign of the divisor |
| `func_8007DF18` | Quotient and remainder for a 16-bit divisor, stored in memory |

The original uses 64-bit instructions. The recovered code divides one bit at a time and
needs no library.

### Unreachable outcomes

All are traps of a division. A game that reaches one stops.

- Division by zero, not taken: `0x8007D1C8`, `0x8007D204`, `0x8007D26C`, `0x8007D2AC`,
  `0x8007D334`, `0x8007D39C`.
- The smallest number divided by -1: `0x8007D2C8`, `0x8007D3B8`.
- `0x8007D35C`: the zero check of the second division in `func_8007DF18`.

These inputs are not compared. The recovered code does not trap.

### Original behavior kept on purpose

`func_8007DF18` extends the sign of its divisor, then divides without sign. A negative
divisor is a huge number there.
