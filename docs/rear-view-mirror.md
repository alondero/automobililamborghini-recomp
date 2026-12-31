# Rear-view mirror

Status: **Implemented**. Off by default.

## For players

Turn it on in F1 settings, **Enhancements**, **Camera**, **Rear-view mirror**.

- A mirror at the top of the screen shows the road and the cars behind you. Left stays
  left, as in a real mirror.
- It shows in the cockpit, hood and bumper views. The views from behind the car already
  show what is around it.
- It is for races with one player. A split screen has no room for it.
- It goes away while you look back, in the pits and after the finish.

The modern race display makes room for the mirror: start lamps, notices and signs move
below it, and the arcade clock moves to the right. With the original display, the mirror
hangs below the lap time.

## How it works

The game can draw up to four views of a race in one frame, one for each player. The mirror
is one more view, drawn after the player's own and before the 2D layer.

| Part | Where |
| --- | --- |
| When it shows, its camera, its reversed projection | `guest/mirror_view.c` |
| What the scene builder does differently for it | `is_mirror_view()` in `guest/scene_builder.c` |
| Its place, its frame, and the commands around the view | `src/lambo_mirror.cpp`, `src/lambo_mirror_shape.cpp` |
| Triangles of a reversed picture, and scene effects | [patch 0100](../patches/README.md) for RT64 |

Players' views count from 1. The mirror is view 0, so its camera uses entries of the
camera tables that nothing else reads.

### What is behind the car

- **Road.** Each road segment has a list of the segments that can be seen from it, in
  every direction, because the original has a look-back button. The scene builder walks
  the list from the player's segment and tests each one against the mirror's own cone.
- **Cars.** Once per update, the game clears the "drawn" mark of every car whose road the
  player's view did not draw. That includes each car behind the player. The mirror ignores
  that mark and tests the direction of each object instead.
- **Distance.** The mirror uses the radius that the original uses for four players,
  because its picture is about as small. Draw distance scales it, as in the other views.

### Room in a frame

All views and the 2D layer share 512 matrices, 32 lights and 7,680 words of commands. A
model at a new place takes a matrix. The most that was used, on circuit 1 for
6 cars and on all six circuits for 16:

| | Matrices of 512 | Lights of 32 | Words of 7,680 |
| --- | --- | --- | --- |
| Player's view, 6 cars | 141 | 6 | 1,526 |
| With the mirror | 194 | 7 | 2,264 |
| Player's view, 16 cars | 405 | 17 | 3,234 |
| With the mirror | 476 | 21 | 4,530 |
| With the original 2D layer too | 484 | 21 | 5,718 |

The mirror stops before it uses the last 40 matrices, 2 lights or 2,600 words. It draws the
road first, so in a very full frame the last cars are missing from the mirror and nothing
else changes.

### What it costs

Measured on Windows with Direct3D 12, 1600x900 window, 1707x960 inside, 2x anti-aliasing,
bumper view, circuit 1, the first 1,000 updates of
`recordings/circuit-1-time-trial-car-0.jsonl`. Each number is the median of the
five-second [`[render-cost]`](ANDROID.md) windows of a run, without the first and last.
Two or three runs each, in turn.

| Milliseconds | 6 cars, off | 6 cars, on | 16 cars, off | 16 cars, on |
| --- | --- | --- | --- | --- |
| One picture, 30 a second | 2.65-2.70 | 2.60-2.95 | 2.65-2.90 | 2.60-2.95 |
| One picture, 120 a second | 1.40-1.55 | 1.50 | 1.60 | 1.65-1.75 |
| Graphics card, 120 a second | 0.55-0.65 | 0.65-0.70 | 0.75 | 0.65 |

The frame rate stayed at 30 and 120. On the game's thread, the mirror took 0.08 ms on
average with 6 cars and 0.09 ms with 16; the longest was 0.65 ms.

### Switching it off

With the setting off, the guest asks the host one question and goes on. It writes no
command and no value. `tests/test_game_flow_parity.cpp` compares every frame with the
original's own code. It also compares 1,000 frames with the mirror against the same frames
without it: the mirror may add one block of commands and use a listed set of drawing
scratch, and it may change nothing else.

A build with `LAMBO_GUEST_VANILLA` leaves the mirror out.

## Limits

- Rain, spray, tire marks, smoke and sparks are not drawn in the mirror. The wet road is.
- Ray-traced shadows are not drawn in it. Cars in the mirror keep the original shadow.
- Speed blur and darker corners leave it out. Glow and colours apply to it.
- With the original display, GET READY, LAST LAP and WRONG WAY are written over the glass.
- Other renderers than RT64 have no mirror.
- Imported World Driver Championship courses, Android, Linux and PS5 are not tested.

## Checks

~~~text
ctest --test-dir build -R "lambo_mirror|lambo_game_flow|lambo_scene|lambo_race_hud_layout|lambo_sky|lambo_rt"
python tools/show_feature.py scenarios/rear-view-mirror.json --renderer rt64
python tools/show_feature.py scenarios/rear-view-mirror-full-field.json --renderer rt64
~~~

The first scenario shows the bumper view without and with the mirror, cars behind the
player, the original display, and a wet night. The second one has 16 cars and checks the
room in a frame. With `--lambo-debug`, a `[mirror] peak` line reports each new maximum.
