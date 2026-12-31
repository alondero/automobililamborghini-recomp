# Frame interpolation

Status: implemented subsystem notes with historical runtime measurements. The
page does not claim a checked-in replay or native regression test for every
measurement below.

Cars are rendered by `func_8000A6C0`'s scene-record walk, which is
[guest source](scene-builder-source.md). Each linked-list iteration calls
`lambo_scene_object_begin(object)` first and `lambo_scene_object_end()` just
before following record offset 6 (the original `0x80009AF8` and `0x8000E400`
positions). Records are stride `0x10C` in the relocated pool at `0x80910000`.
The calls bracket each iteration, including the culled paths, without changing
the original meshes.

The record flag `0x8` identifies the car draws in the measured race path:
slots 1, 4, 7, 10, 13 and 16 submit a body followed by four wheels. Their
matrix pool addresses alternate between buffers and their traversal order
changes with visibility. RT64 must therefore match by record and part order,
not by pool address, screen position or estimated angular velocity.
The group ID includes the current viewport (`s16[0x800CE6A6]`, 1 through 4) so culling
one player's view cannot shift another player's ordinal matches. Other
records retain automatic matching within their own record group.

The frame builder initializes that viewport counter at runtime `0x80004AA8`
and advances it at `0x80005124`. Do not use `0x80098732`: it is the race lap
high-water mark, updated at `0x80029794` from the player lap field at
`0x800A5EF0 + player * 0x84`. Using that field changed all car IDs on start-line
crossings, including the initial crossing in Arcade. The cars lost their previous
transforms for one game frame, then translation interpolation stayed disabled
for another while velocity history recovered. The camera continued interpolating,
making the car's two-frame jump look like a camera reset. Close chase settings
make this especially visible.

If an explicitly ordered group's transform count changes, patch 0006 leaves
that group unmatched for one frame. It must not pair a shortened sequence
with the beginning of an old sequence. Rigid car geometry keeps vertex and
texture-coordinate interpolation disabled.

Patch 0006 also detects anonymous camera rotations greater than 20 degrees
per game frame using the normalized three-axis basis. It resets all camera
interpolation components together, including translation. Small pans retain
interpolation; explicit projection tags retain control of their own policy.
This prevents the singular midpoint of a front-to-rear camera reversal.
It is an angular cut detector, not a detector of every possible camera teleport.

The rear-view mirror's projection has a tag, so that RT64 never pairs it with the main
view. It asks for the blend that an anonymous camera gets, and patch 0100 gives it the same
cut guard. A camera must blend its turn and its movement together. The world's origin is
hundreds of view units away and the road is one unit below the glass, so an old turn with a
new movement puts the eye below the road. `G_EX_COMPONENT_AUTO` does that for one game frame
each time the movement changes direction. `lambo_mirror` checks the height of the eye.

## Brake lamp

A car draws a fifth part after its wheels while its brake lamp is lit. In the
car's own group, that part changes the transform count when the brakes go on
or off. RT64 then draws the whole car without interpolation for one frame while
the camera still moves smoothly, which looks like a camera jolt.
`lambo_scene_lamp_begin(object)` gives the lamp a group of its own, with bit
`0x40000` set in the ID. The car's group always holds a body and four wheels.

A temporary trace of the RT64 matcher showed the change in a windowed run of
`scenarios/pedal-brake.json` before the fix: group `0x10010001` went from 5 to
6 transforms on a button press at 105 speed units, and back at 81.

## Regression evidence

The September 2026 Viewer reproduction runs at 30 Hz game updates and
120 Hz presentation. Enter Viewer during the starting countdown and sweep
the camera around the stationary grid, then return to the chase camera.
Per-record AUTO tagging alone still swaps wheel pairs inside a car:
one captured frame pairs `t14 <- p15`, `t15 <- p14`, `t16 <- p17`, and
`t17 <- p16`, creating false displacements of 1.58 and 1.66 units.

Across comparable grid/Viewer captures, that intermediate implementation
recorded 536 car-part matches with displacement greater than 0.1 units out
of 9,035. Ordered car groups recorded zero out of 9,105. These measurements
come from temporary instrumentation of the real RT64 matcher; the logs are
local artifacts and the instrumentation is removed from the shipped patch.

Automated coverage:

- `lambo_interpolation_tags`: production GBI emission, balanced groups,
  record identity, brake lamp identity, car/scenery ordering, four distinct viewport IDs and stable
  identities across lap high-water marks 0 through 30.
- `lambo_brake_lamp`: the ROM's brake and part code with the guest vehicle update
  and scene builder. The car's group is the same with the lamp on and off.
- `lambo_rt64_scene_matching`: real RT64 frame matching, reordered objects,
  newly visible objects, the stationary-wheel phase trap, changed part counts,
  a 180-degree camera cut, and explicit projection policy. Switching car ordering back to AUTO reproduces
  `Wheels swapped within the same car`.
- `lambo_rt64_angular_velocity_finite`: finite angular velocity and camera
  cut boundaries at 19/21 degrees, yaw/roll cuts, scaled/invalid bases and valid
  midpoint matrices.

The scene-matching test feeds production-emitted car IDs across a start-line
transition into the real RT64 matcher. Both it and the tag test fail with the old
lap-based ID. A 600-update Circuit 1 Arcade replay using `harness-smoke.jsonl`
reproduced the reported jump at workload 241: the player's five IDs changed from
`0x10000001` to `0x10010001`, all five matches were lost, and translation resumed
at workload 243. This was measured with buffered native renderer traces; a time
trial comparison did not trigger the same lap-field transition.
With the viewport fix, that same Arcade replay retains all five mappings and
translation interpolation through workloads 240 through 243; no player-part
mapping is lost after the initial scene appears during the 600-update run.

The three guest calls are registered in `src/lambo_guest_patches.cpp`.
Changes to patch 0006 use the existing desktop, Android and CI patch paths.
