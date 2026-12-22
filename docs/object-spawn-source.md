# USA object spawner source replacement

Status: **Implemented**. [guest/object_spawn.c](../guest/object_spawn.c)
replaces the complete function `func_80011F70`, runtime
`0x80011370..0x8001227C`, body SHA-256
`f311442f7c39400f864f5c286ecc30928d6a06d2b1c21088f0c39fc9eeaf2f89`.
The shared oracle method, game runs, limits and record layouts are in
[race core source](race-core-source.md).

## What it does

It adds one object to the scene: a car, its shadow, or another moving or fixed
model. Race setup calls it eight times. Three small helpers call it at
`0x800127A8`, `0x8001280C` and `0x80012868`. It runs on the game thread.

There are twelve arguments, four in registers and eight on the stack: part
table, flags, channel, category, texture, parent, position as three floats, and
rotation as three whole degrees. It returns the object number, or -1.

1. Take a record from the free object list.
2. Link it into the moving or fixed list, by flag, and to the end of its
   parent's chain.
3. Reset its orientation, velocity and position.
4. Take a matrix block if the flags ask for one.
5. Take one part for each entry of the model's part table.

If the parts run out, `func_80011ADC` frees the object again and the result
is -1.

## Original behavior kept on purpose

When the part list is not empty, the original writes the new part's links into
the record with the *object's* number. It also leaves the list tail alone. The
free list and each object's own chain are not affected.

## Unreachable outcomes

At `0x800117D4` the original tests for the end of the parent's chain right after
it found that the chain is not empty.

## A wrong boundary hid a missing function

The symbol table used to give this function `0x1228` bytes. The real body is
`0xF0C` bytes. The extra bytes are a different function, `func_80012E7C`, at
`0x8001227C`. Because the ranges overlapped, the port ran `func_80012E7C` as an
empty stub.

`func_80012E7C` adds one part to an object. Its only caller, `0x80029320` in
`func_80029DCC`, uses it when a car starts to brake. The new part has its own
opacity. Holding the brake raises it, and `func_8002A070` lowers it after
release, then frees the part and clears the car's brake latch (`0xAC` in the
vehicle record). Physics reads that latch.

With the stub, the part was never made. The release code then faded some other
record, and the latch could clear at the wrong time. The function is now
recompiled from the ROM like its neighbours.

This changes the game a little, on purpose. Two of the eight comparison replays
described in [race core source](race-core-source.md#game-runs) now differ from
the old build:

| Replay | Vehicle records that differ | First difference |
|---|---:|---|
| Single race, circuit 3, reversed | 169 of 3,600 | Latch of a computer car, then its path |
| Single race, circuit 2, long | 21 of 10,980 | Latch only |

The same build with only this function stubbed again matched the old build
exactly, so nothing else causes the difference. The part looks like a brake
light from its use, but it was not checked on screen, and no original console or
emulator run was compared.

Each car needs at most one such part. With 16 cars, 47 or 48 of the 128 parts
were free in four races.

## Verification

~~~text
cmake --build build --target lambo_object_spawn_parity_tests
ctest --test-dir build -R lambo_object_spawn_parity --output-on-failure
python -m unittest tests.test_race_core_evidence
~~~
