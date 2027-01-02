# Ghosts, replay and photo mode

Status: **Implemented**. All of it is off until you turn it on. Turned off, races are the
original ones.

## For players

### Ghosts

In Time Trial, a see-through car drives an earlier lap next to you. You cannot touch it,
and it does not touch you. It fades when you get close, so that you can see the road.

Set **Ghost car** in F1 settings, **Enhancements**, **Races**:

| Choice | Who drives |
| --- | --- |
| Off | Nobody. |
| Best lap | Your own fastest lap. When you beat it, the new lap takes its place at once. |
| Chosen | The lap that you picked on the **Ghosts** page. |

The Ghosts page is in the launcher, and behind the ghost at the top of the F1 settings. It
lists your laps by course. You can race against one, delete it, export it to a file for a
friend, or import a friend's file.

Your laps are saved in the `ghosts` folder next to your settings, whatever you choose. The
fastest 20 laps of each course stay. A course has its own laps for reverse, for mirrored
and for each [game rate](native-tick-rate.md) and physics rate: "60/120 Hz" is a game rate
of 60 with a physics rate of 120, and "60 Hz" has 60 for both. Laps with frozen timers or infinite time
are not saved, and neither is a lap during which you change one of the two rates.

### Replay

Turn on **Replay and photo mode** in the same place, before the race starts. Then open
**Watch replay** in the pause menu, or press L when the race is over.

| Button | Keyboard | What it does |
| --- | --- | --- |
| A | X | Play or pause |
| D-pad left, right | F, H | Back or on by 5 seconds. Hold it to wind. |
| Stick | arrow keys | Wind slowly. Around the car in the Orbit camera. |
| D-pad up, down | T, G | Full speed, half speed or quarter speed |
| R | E | The next camera: trackside, chase, orbit or hood |
| L | Q | The next car |
| Z | Z | Photo mode |
| B | C | Back to the race |

The port remembers the last ten minutes. Watching changes nothing in the race: it goes on
exactly where you left it.

### Photo mode

Open **Photo mode** in the pause menu, or press Z in a replay.

| Button | Keyboard | What it does |
| --- | --- | --- |
| A | X | Take a picture |
| Stick | arrow keys | Turn around the car |
| C buttons or right stick | I, J, K, L | Move the picture |
| L, R | Q, E | Closer or further away |
| D-pad up, down | T, G | Choose a setting: view angle, tilt or background blur |
| D-pad left, right | F, H | Change it |
| Z or Start | Z or Return | Hide or show the settings |
| B | C | Back |

Pictures are PNG files in the `screenshots` folder next to your settings. They have the size
of the game's window and show only the scene: no settings, no race display.

The camera stays close to the car and above the ground.

## How it works

| Part | Where |
| --- | --- |
| What makes one car look as it does in one update | `src/lambo_pose.cpp` |
| The `.ghost` file, the folder, the gap to a ghost | `src/lambo_ghost.cpp` |
| Recording laps, driving the ghost | `src/lambo_ghost_runtime.cpp`, `guest/ghost_car.c` |
| The Ghosts page | `src/ui/lambo_ghosts_view.cpp`, `assets/frontend/ghosts.rml` |
| The last ten minutes, cameras and controls | `src/lambo_replay_viewer.cpp` |
| Showing a recorded moment in the running game | `src/lambo_replay_viewer_runtime.cpp`, `run_watch_camera()` in `guest/race_camera.c` |
| Its controls on the screen | `src/ui/lambo_replay_view.cpp`, `assets/frontend/replay.rml` |
| Saving a picture | `src/lambo_photo_mode.cpp`, patch 0104 |
| The background blur | patch 0105 |

Both patches are described in [patches/README.md](../patches/README.md). The pause menu is in
[HUD dispatch](hud-dispatch-source.md).

### One car in one update

A `Pose` holds 19 numbers and 30 whole numbers of a car, exactly as the game has them:
place, slope, wheels, brake lamp, light and sounds. A recorded update is put back to the
last bit. Between two updates the values are blended, except after a jump.

### The ghost

The ghost is one more object of the scene, outside the list of cars that the game updates.
No collision, rank or driver knows about it. It is drawn with a copy of the car whose
drawing mode blends with the picture. The copy is in the port's memory, and the game's own
data does not change.

### The `.ghost` file

All numbers have the low byte first.

| Part | Content |
| --- | --- |
| `LGHO`, version, size of the header | 4, 2 and 2 bytes. The version is 1. |
| Header | game, course, direction, physics rate, game rate, model, car, driver, lap time in 60ths of a second, updates in a second, handling |
| Four numbers of 4 bytes | how many samples, the unpacked and the packed size, and a checksum of the header and the packed bytes |
| Packed bytes | the pose and the controller of each update. One value after the other through the whole lap, as the change since the update before, then zlib |

Files come from other players. The reader checks every size and number, and refuses a file
that is damaged, too long or for another game.

### Watching

`lambo_watch()` asks the host once in each race frame whether it shows a recorded moment.
If it does, the host keeps the parts of guest memory that it is about to change, writes the
recorded cars there, and the guest only builds the picture. After the picture is made, the
host puts the memory back. So the race never sees a recorded place, and the race clock, which
stands still while a pause menu is open, stands still here too.

Modern effects such as smoke are made again from what they were told in the race. The
original game's smoke is not recorded. Sounds other than the engine are silent.

## Limits

- Turned on in the middle of a race, the replay starts there.
- A replay is not a file. It is gone when the next race starts.
- Loading a saved state forgets the part of the replay after it.
- The replay does not show the ghost.
- The sky, pit crews and signs are those of the moment when you paused.
- No picture can be taken with `--headless`.

## Checks

- `tests/test_ghost_replay.cpp`: a lap comes back bit for bit, broken files are refused, the
  ghost moves without jumps, and the folder keeps the fastest laps.
- `tests/test_replay_viewer.cpp`: controls, cameras and their limits, and winding.
- `tests/test_photo_mode.cpp`: file names, the picture's pixels, a full disk.
- `tests/test_replay_layout.cpp`, `tests/test_ghosts_layout.cpp`: the pages at the window
  sizes that players use.
- `tools/verify_ghosts.py` plays the game: the saved lap has every place where the car was,
  the ghost drives exactly that lap, and a race with a ghost is the race without one.
- `tools/verify_replay.py` plays the game: every place in the replay is one where the car
  was, and the race after watching is the one that was only paused.
- `scenarios/replay-and-photo.json` shows all cameras, photo mode and a saved picture, and
  `scenarios/ghost-and-replay.json` a ghost next to a standing player.
- `tools/run_scene_effects_probe.py` checks the background blur on a real or software
  graphics driver.
