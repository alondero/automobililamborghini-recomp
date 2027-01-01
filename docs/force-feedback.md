# Force feedback

The game can push back through a steering wheel and through the triggers of some
controllers. Everything here is off by default and is for player one.

Status: **Experimental**. It was tested with simulated devices only. How it feels on
a real wheel, Xbox controller or DualSense is **Unverified**, and so is the
direction that a real wheel turns.

## Turn it on

Open **Driving**, **Force feedback**, and choose **Apply**.

| Option | Default | What it does |
| --- | --- | --- |
| Steering wheel force feedback | Off | The wheel pulls toward straight ahead, goes light when the front tyres slide, and shakes on kerbs, rough ground and walls. |
| Force strength | 0.50 | How strong the forces are. Start low. |
| Wheel damping | 0.20 | Makes the wheel heavier to turn. Raise it if the wheel swings by itself. |
| Force deadzone | 0.00 | Leaves out weak turning forces. Raise it if the wheel rattles on a straight road. |
| Reverse wheel forces | Off | Turn it on if the wheel pulls away from straight ahead. |
| Trigger rumble | Off | For controllers with motors in the triggers, such as Xbox One and Xbox Series. The left trigger pulses when the brakes lock the wheels. The right one shakes when the rear wheels spin. |
| DualSense triggers | Off | The brake trigger gets stiffer as you press it, and the right trigger clicks when a gear goes in. |

Hold the wheel when a race starts. The forces stop in menus, in a pause, in replays
and when the race ends.

The wheel must also steer the game. If it does not appear in **Controls**, it needs
a [controller mapping](controllers.md#custom-controller-mappings). A device that
cannot do one of these things is left alone, with no message on screen. The log
names the wheel that was opened.

## How it works

| Part | File |
| --- | --- |
| Forces and the SDL haptic device | `src/controls/lambo_ffb.cpp` |
| Trigger effects | `src/controls/lambo_haptics.cpp` |
| Settings, and the call from the main thread | `src/ui/lambo_feedback.cpp` |

Both read the [car telemetry](physics-telemetry.md), 30 samples a second. They write
nothing to the game, so a race plays the same with them on.

- **Turning force.** The front tires pull toward the way that the car travels. The
  force follows the angle between the two, the load on the front wheels and the
  speed. A sliding front tire loses up to 80% of it.
- **Vibration.** The game has no surface for kerbs. Wheels on both sides of the
  road's edge count as a kerb, and all wheels beside the road as rough ground. A
  wall adds a short jolt.
- **Lockup.** In the game, full brake below a wheel rate of 2000 stops the wheel
  (`hold_brake()` in `guest/vehicle_physics.c`). The left trigger uses that rule.
- **Safety.** Every force is limited to the wheel's range. It lasts half a second and
  is renewed while you drive, so it ends by itself if the game hangs. A pause
  stops it, and closing the game releases the device.
- **DualSense.** The report goes through `SDL_GameControllerSendEffect`, and only to
  USB and Bluetooth IDs `054C:0CE6` and `054C:0DF2`. Its layout is the one in SDL's
  own driver and test program.

`LAMBO_FEEDBACK_TRACE=1` logs the telemetry and the resulting forces, when
debug messages are shown (`--verbose`).

## What was checked

`tests/test_ffb_and_haptics.cpp` replaces SDL's haptic and trigger functions with
recorders. It checks that there is no force without a driver, that the force opposes
the steering and fades as the front slides, the two trigger signals, the limits, and
the release on disconnect and exit. `tests/test_frontend_settings.cpp` checks the
settings with virtual controllers.

In the running game on Linux, with a simulated wheel and controller, steering right
gave a force to the left and the reverse. Hard braking pulsed the left trigger and
wheelspin the right one. Steady cornering in those runs was 2 to 3 degrees of tire
angle, and the force is tuned to that.

Not checked: any physical device, Windows, Android, and a DualSense in the running
game.
