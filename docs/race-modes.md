# Reverse, mirrored courses, records and championships

Status: **Implemented**. With Mirrored off and no championship of your own, races are the
original ones.

## For players

### Reverse

Every circuit also runs the other way. The game opens that when you win the Expert
championship. To open it at once, set **Reverse circuits** to Always open: F1 settings,
**Enhancements**, **Races**. Then choose the direction in [quick race](quick-race.md) or on
the game's own setup screens.

### Mirrored

**Mirrored** shows every course as in a mirror: left turns become right turns. You steer to
what you see. The map, the radar and the turn signs follow. Text and the race display stay
readable. Writing that is part of the scenery is reversed, as in a real mirror.

Set it in **Enhancements**, **Races**, or choose a mirrored direction in quick race. It
changes with your next race. It works with reverse, with imported courses and with more
players. The demo race on the title screen stays original.

### Records

The game keeps lap records for its six circuits. The port keeps the best five laps and the
best five races for everything else too. These have records of their own:

- each circuit and each [imported course](wdc-tracks.md)
- forwards and reverse
- normal and mirrored
- each [physics rate](physics-rate.md) and [game rate](native-tick-rate.md)

If you change a rate during a lap, that lap does not count. Your next lap does. A race with
two rates has no race record.

Where the game has no record of its own, the display shows the port's best lap as the time
to beat. The save of the game is never used for those courses. Races with frozen timers or
infinite time do not count.

### Your own championship

Open **Championship** in the launcher, or the cup at the top of the F1 settings.

- Choose 3 to 12 rounds. Each has its own course, direction, laps and weather. You can mix
  the game's circuits and imported courses.
- Choose the number of cars, the level, your car, its paint and the gearbox for the season.
- Start the season. After each race the page shows the points.

The first ten cars get 25, 18, 15, 12, 10, 8, 6, 4, 2 and 1 points. With equal points the
car with more wins is in front, then more second places, and so on.

A season is saved after each round. You can stop and go on another day. A race that you
leave does not count, and you can start it again. The championship is for one player.

## How it works

| Part | Where |
| --- | --- |
| Which course a race is on, and whether it is mirrored | `src/lambo_course.*` |
| The mirrored picture | `patches/0102-rt64-mirrored-view.patch`, `FLOW_SEAM_VIEWS_END` |
| Steering, signs, map and sound sides | `lambo_is_mirrored()` in `guest/` |
| Best laps and races | `src/lambo_records.*` |
| The season and its points | `src/lambo_championship.*` |
| The championship page | `src/ui/lambo_championship_view.*`, `src/ui/lambo_championship_page.*` |

### Mirrored

The track, the physics and the computer drivers do not change. The renderer reflects each
projection matrix of the race from left to right and swaps the winding of the triangles.
The guest turns the steering demand round for the players' cars, so the picture and the
wheel agree. The same movement of the stick therefore takes the car to the other side of the
track data than in a normal race.

The pit stop is not reflected. The stick moves things across it there.

### Records

`records.json` is next to the settings. A key is the course, the direction, the mirror and
the physics rate, such as `circuit-2/reverse/60hz`. A race key adds the number of laps.
Times are in 60ths of a second. The file is written to a temporary name first, so a crash
leaves the old one or the new one. A file that cannot be read is renamed to
`records.json.bad`.

The guest asks `lambo_lap_record()` once the course is loaded. A negative answer means that
the game's own record counts: a stock circuit, not mirrored, at the original physics rate.
That answer is for the rates that the race began with. `lambo_lap_done()` says whether a lap
was driven at those rates from line to line. If not, the guest leaves its record alone. The
port files a lap under the rates that it was driven at. `src/lambo_course.cpp` keeps them in
guest memory, so a saved state brings them along.

### Championships

A round is a single race that the port starts as quick race does. When the race ends, the
port takes the order of the finish from the [race snapshot](modern-hud.md). Cars that are
still racing keep the order on the road. The round changes the weather, mirrored and cars
settings. You get your own back when the menus return.

`championship.json` holds the plan and the order of each finish. The points are counted
from those.

## Checks

~~~text
ctest --test-dir build -R "records_and_championship|championship_layout|course|lap_times|minimap|race_signs|frame_seams"
~~~

- `tests/test_records_and_championship.cpp`: keys that do not mix, places and ties, damaged
  files, points, the order of equal drivers, and a season across restarts of the port.
- `tests/test_championship_layout.cpp`: the page from 640x480 to an ultrawide window.
- The parity tests of the lap times, map, signs and vehicle update: with Mirrored off each
  body is the ROM's. With it on, only the side changes.
- `tools/verify_mirrored_race.py` plays the same turn normally and mirrored: the car goes to
  the other side of the track data, the world is reversed on the screen and the race display
  is not.
- `scenarios/mirror-and-championship.json` plays a season of its own from round to round.
