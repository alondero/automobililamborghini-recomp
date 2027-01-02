# USA pace control source replacement

Status: **Implemented**. [guest/pace_control.c](../guest/pace_control.c)
replaces the complete function `func_80009158`, runtime
`0x80008558..0x80009920`, body SHA-256
`c3ec2facfa3671eac268d8b72db42e31091bc0bd08463650329272b366992240`.
The shared oracle method, game runs, limits and record layouts are in
[race core source](race-core-source.md).

## What it does

The [race frame](game-flow-source.md) calls it once an update from `0x80002B80`,
on the game thread. It does nothing outside the active race or while the race is
paused. It has no arguments and calls no other function.

It measures how far each car has come as laps times 100 plus the lap percentage.
Then it gives each car a target pace, where 100 is normal, and moves the car's
pace toward it. The pace sets a gearing ratio and extra grip.

**Players.** Alone, or with catch-up off, a player settles at 100. With catch-up
on and two or more players, a player behind the leader gets up to 109.

**Computer cars.** Below 140 on that scale the pace depends on the grid place
alone, except in the demo. After that:

- A car behind its grid place chases the car now holding that place.
- A car too far behind the leader for its rank speeds up.
- Any other car returns to its base pace.

**Rookie help.** On the first difficulty, a lone player more than 35 percent of
a lap behind the leader also slows the computer cars near the leader.

The table of gaps by rank and the table of pace limits by grid place have nine
entries. A [larger field](race-fields.md) reuses the last one. That rule used to
be three generated hooks.

## Port features in this function

With **Driver pace** on Fair or Rivals ([computer drivers](rivals.md)) a computer car gets a
pace of its own, from its channel, the level and the skill setting. It never exceeds 100, the
pace of a player's car. The Rivals pace adds at most 4 for the gap to the best player. The
help for rookies is off. The function also puts a car that made no way for 240 updates back
on the road. Its five tables are in [race fields](race-fields.md). The host answers through
`lambo_rival_option()`. On Original none of this runs, and the parity test covers the rest.

## Original behavior kept on purpose

The loop that slows computer cars stops one channel short, so the last car is
never slowed.

## Unreachable outcomes

At `0x80009288` a gap that was just found to exceed its limit by one is tested
for being positive. At `0x80008F2C` a search is tested against an empty field,
which never enters the loop around it.

## Verification

~~~text
cmake --build build --target lambo_pace_control_parity_tests
ctest --test-dir build -R lambo_pace_control_parity --output-on-failure
python -m unittest tests.test_race_core_evidence
~~~
