# Computer drivers, slipstream and the starting grid

Status: **Implemented**. Everything here is off by default, and then the race is the
original game.

## For players

Open F1 settings, **Enhancements**, **Races**.

**Computer drivers** changes how the other cars race you.

| Choice | What they do |
| --- | --- |
| Original | The drivers of the N64 game. They slow down in front of you and speed up behind you. |
| Fair | Every driver has one pace for the whole race, and the same car physics as you. Nobody waits. |
| Rivals | As Fair, but the cars stay closer together. They push a little harder behind you and ease off a little in front. |

Fair and Rivals drivers also catch their own slides, look for a free side before they
pass, and wait behind you when there is none.

**Driver skill** is for the Fair and Rivals drivers. 100% is a normal driver of the level
that you choose, Novice or Expert. Lower is slower, with more mistakes. Higher is faster
in corners.

**Slipstream** lets a car catch up close behind another one. It works above 150 km/h and
within 25 metres, for you and for the computer cars.

**Starting grid** is Original (you start at the back), Random or Reverse (you start in
front, and the fastest cars start at the back). It changes with your next race.

The demo race on the title screen always stays original.

## How it works

| Part | Where |
| --- | --- |
| What the guest can ask, one number at a time | `guest/rival_options.h` |
| A pace of their own, and the gap in the pack | `pace_rival()` in `guest/pace_control.c` |
| Catching a slide, and passing with care | `catch_slide()` and `pass_with_care()` in `guest/race_ai.c` |
| Less drag behind another car | `drag_share()` in `guest/vehicle_physics.c` |
| Back to the road | `help_stranded()` in `guest/pace_control.c` |
| Places on the grid | `add_entrant()` in `guest/race_setup.c` |
| The answers | `src/lambo_rivals.cpp` |

### Pace

The original gives every computer car a pace in percent. It limits the throttle, and sets
the gearing and the grip. Above 100 a car has more grip than a player's car can have. The
original changes the pace with the gap to the leader: [pace control](pace-control-source.md).

A Fair driver's pace is a constant:

- 86 for Novice and 93 for Expert
- up to 2 more for the first driver of the field and 2 less for the last
- 0.5 more or less for each percent of skill
- never above 100, so the grip and gearing are at most those of a player's car

A Rivals driver adds 0.4 for each percent of a lap that the best player is ahead, or takes
it away when the player is behind. The most is 4, the result still stays at 100 or below,
and it moves by 0.05 in an update.

Skill also changes the speed for bends by 0.5%, the length of a mistake by 1%, and the
time between mistakes, for each percent.

### Driving

The original drivers steer up to 35 degrees at any speed and do not correct a slide. On
Expert, many of them spin in each lap. Fair and Rivals drivers steer against a slide:
2 degrees for each degree beyond the first 2, at twice the original steering rate.

To pass, they stay on the side they are on while it has road and no third car. Else they
take the other side. Without a free side they lift within 14 metres of a car in front,
unless they already drive slower than 40 km/h.

A car that makes no way for 8 seconds goes back to the middle of the road, at the last
place where it was on it. It waits until no other car is near. The original leaves such a
car where it is, for the rest of the race.

### Slipstream

The drag of the game takes 0.03% of the speed in each update. Right behind another car,
60% of that goes away. The share falls to none at 25 metres. The car in front must be
within 2 metres to the side and go the same way, at more than half the speed.

### Random grid

The order comes from the random numbers that the game draws for its drivers when a race is
set up. The same input recording gives the same grid.

## Checks

- `tests/test_ai_pace_modes.cpp`: a stranded car goes back to the road; a fair pace does not change with any gap from 0 to 200%
  of a lap, in front or behind; the pack keeps within its limits; the slipstream works only
  where it should; every car has its own place on the grid.
- `tests/test_pace_control_parity.cpp`, `tests/test_race_ai_parity.cpp` and
  `tests/test_vehicle_physics_parity.cpp`: with the settings off, each body is the ROM's.
- `tools/verify_ai_modes.py` races 16 real cars on every circuit. It checks that laps get
  faster with skill, that as many cars finish a lap as originally, that they spin less, and
  that the leaders do not wait for a player who stands still.
