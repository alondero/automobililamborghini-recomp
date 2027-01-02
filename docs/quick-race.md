# Quick race

Status: **Implemented**.

## For players

One page sets up a whole race. Open it in one of two ways:

- **Quick race** in the launcher.
- The flag at the top of the F1 settings menu, also during a race.

| Line | Choices |
| --- | --- |
| Race | Single race, time trial or championship |
| Circuit | The six circuits, and the [World Driver Championship](wdc-tracks.md) circuits when they are on |
| Direction | Normal, reverse, [mirrored](race-modes.md), or reverse and mirrored. An imported course has its direction in its name. |
| Laps | 1 to 30 |
| Weather | As in [weather and time of day](weather.md) |
| Cars | 2 to 16 |
| Level | Novice or expert |
| Car, paint | The eight cars in three paints each |
| Gearbox | Automatic or manual |

Up and down choose a line. Left and right change it. Your Apply control, F by
default, starts the race from any line.

The hints below the buttons show the keys or controller buttons for the device
you are using. Choose shows the arrow keys on a keyboard and the D-pad on a
controller, which are the keys that move around the page. Start race and Back
show your Apply and Back controls from your Controls profile, so they follow
remaps. They update when you pick up another device. An input with no binding
shows **Not set**. See
[controllers and input](controllers.md#player-facing-behavior).

- Weather and cars are the same settings as on the Enhancements page. The page changes them
  when you start the race.
- A championship uses the circuits, laps and directions that are set up in the game. For one
  of your own, see [your own championship](race-modes.md#your-own-championship).
- Cars and reverse circuits that you have not won stay locked. The Reverse circuits setting
  opens the circuits at once. The launcher does not know
  yet what you have won. If something is still locked when the race starts, the game takes
  the Diablo or the normal direction and tells you.
- The page is for one player. For more players, use the game's own menus.
- Starting a race from here leaves the race that is running.

## How it works

`src/lambo_quick_race.*` holds the choices and the rules. Starting a race hands one
`launch_option` list (`guest/launch_request.h`) to `lambo_warp_race()`, and
`guest/game_states.c` starts the race the way it starts one from the developer warp. The
game's own race setup does the rest. A race waits until the game has read the save.

`src/ui/lambo_quick_race_view.*` fills the page and takes its keys and clicks.
`src/ui/lambo_quick_race_page.*` shows and hides it.

## Checks

~~~text
ctest --test-dir build -R "lambo_quick_race|lambo_warp|lambo_race_launch|lambo_launcher_menu"
python tools/show_feature.py scenarios/quick-race.json --renderer rt64
~~~

`lambo_quick_race_layout` walks through every line with the keys and the mouse, from 640x480
to 5120x1440 and in a tall window, and lays out keyboard, controller and long prompt names
with PromptFont loaded. The scenario starts one race from the launcher and
another from the settings menu during that race.
