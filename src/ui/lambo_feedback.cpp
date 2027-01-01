#include "lambo_feedback.h"

#include <cstdlib>
#include <optional>
#include <variant>
#include <vector>

#include <SDL.h>

#include "controls/lambo_ffb.h"
#include "controls/lambo_haptics.h"
#include "lambo_course.h"
#include "lambo_driving_assists.h"
#include "lambo_input_gate.h"
#include "lambo_log.h"
#include "lambo_physics.h"
#include "recompinput/players.h"
#include "recompui/config.h"

namespace lambo::ui {
namespace {
lambo::ffb::Settings wheel_settings;
lambo::haptics::Settings trigger_settings;
lambo::ffb::Feel wheel_feel;
lambo::haptics::Feel trigger_feel;
lambo::ffb::Wheel wheel;
lambo::haptics::Output trigger_output;

// Player one's controllers: all of them until players are assigned, as for rumble.
std::vector<SDL_GameController*> controllers() {
    std::vector<SDL_GameController*> found;
    const auto add = [&](SDL_GameController* controller) {
        if (controller && SDL_GameControllerGetAttached(controller)) found.push_back(controller);
    };
    if (!recompinput::players::is_single_player_mode()) {
        add(recompinput::players::get_player(0).controller);
        return found;
    }
    for (int i = 0; i < SDL_NumJoysticks(); ++i)
        add(SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(i)));
    return found;
}

// LAMBO_FEEDBACK_TRACE=1 writes what the devices are asked for: every physics update of a
// race, otherwise four times a second.
void trace(const LamboVehicleTelemetry* car, const lambo::ffb::Force& force, const lambo::haptics::Triggers& triggers) {
    static const bool on = [] {
        const char* value = std::getenv("LAMBO_FEEDBACK_TRACE");
        return value && value[0] == '1';
    }();
    static Uint32 last = 0;
    static unsigned update = 0;
    if (!on || (car ? car->update == update : SDL_GetTicks() - last < 250)) return;
    last = SDL_GetTicks();
    update = car ? car->update : 0;
    if (!car) {
        LAMBO_LOG("ffb", "idle torque=%.3f vibration=%.3f left=%.2f right=%.2f\n",
                  force.torque, force.vibration, triggers.left, triggers.right);
        return;
    }
    LAMBO_LOG("ffb", "speed=%d steer=%d forward=%.2f side=%.2f yaw=%.4f brake=%.2f rate=%.0f slip=%.2f/%.2f spin=%.2f surface=%d "
              "wall=%.1f torque=%.3f vibration=%.3f left=%.2f right=%.2f\n",
              car->speed, car->steering, car->forward_speed, car->side_speed, car->yaw_rate, car->brake,
              car->wheel[0].roll_rate, car->wheel[0].slip, car->wheel[1].slip, car->wheel[2].spin, car->wheel[0].surface,
              car->wall_impact, force.torque, force.vibration, triggers.left, triggers.right);
}
}

void add_feedback_options(recomp::config::Config& page) {
    const lambo::ffb::Settings defaults;
    page.add_bool_option("wheel_feedback", "Steering wheel force feedback",
        "A wheel with force feedback pulls toward straight ahead, goes light when the front tyres slide, and shakes on kerbs, rough ground and walls. "
        "Hold the wheel when a race starts.", defaults.enabled);
    page.add_number_option("wheel_strength", "Force strength", "How strong the forces are. Start low.", 0, 1, .05, 2, false, defaults.strength);
    page.add_number_option("wheel_damping", "Wheel damping", "Makes the wheel heavier to turn. Raise it if the wheel swings from side to side by itself.", 0, 1, .05, 2, false, defaults.damping);
    page.add_number_option("wheel_deadzone", "Force deadzone", "Leaves out weak turning forces. Raise it if the wheel rattles on a straight road.", 0, lambo::ffb::kMaxDeadzone, .01, 2, false, defaults.deadzone);
    page.add_bool_option("wheel_reverse", "Reverse wheel forces", "Turn this on if the wheel pulls away from straight ahead.", defaults.reverse);
    page.add_bool_option("trigger_rumble", "Trigger rumble",
        "On Xbox controllers with motors in the triggers: the left one pulses when the brakes lock, the right one when the rear wheels spin. "
        "Uses the Rumble strength in General.", false);
    page.add_bool_option("adaptive_triggers", "DualSense triggers",
        "On a PlayStation 5 controller: the brake gets stiffer as you press it, and the accelerator clicks when a gear goes in. "
        "Uses the Rumble strength in General.", false);
    for (const char* id : {"wheel_strength", "wheel_damping", "wheel_deadzone", "wheel_reverse"})
        page.add_option_hidden_dependency(id, "wheel_feedback", false);
}

void read_feedback_options() {
    auto& page = recompui::config::get_config("driving-controls");
    const auto on = [&](const char* id) { return std::get<bool>(page.get_option_value(id)); };
    const auto number = [&](const char* id) { return float(std::get<double>(page.get_option_value(id))); };
    wheel_settings = {on("wheel_feedback"), number("wheel_strength"), number("wheel_damping"), number("wheel_deadzone"),
                      on("wheel_reverse")};
    trigger_settings.rumble = on("trigger_rumble");
    trigger_settings.adaptive = on("adaptive_triggers");
}

void update_feedback() {
    const Uint32 now = SDL_GetTicks();
    static Uint32 before = now;
    const float seconds = float(now - before) / 1000.0f;
    before = now;
    // Empty in menus, in a pause and outside a race; racing() leaves out demos, replays
    // and a finished race.
    std::optional<LamboVehicleTelemetry> sample;
    if (lambo::driving::racing() && !lambo::input_gate::guest_input_suppressed()) sample = lambo::physics::telemetry(1);
    const LamboVehicleTelemetry* car = sample ? &*sample : nullptr;

    const auto force = wheel_feel.step(car, wheel_settings, seconds);
    if (wheel_settings.enabled) wheel.apply(force, wheel_settings.reverse != lambo::course::mirrored.load(std::memory_order_relaxed), now);
    else wheel.close();

    trigger_settings.strength = float(recompui::config::general::get_rumble_strength()) / 100.0f;
    const auto triggers = trigger_feel.step(car, seconds);
    if (trigger_settings.rumble || trigger_settings.adaptive) trigger_output.apply(controllers(), triggers, trigger_settings, now);
    else trigger_output.close();
    trace(car, force, triggers);
}

void stop_feedback() {
    wheel.close();
    trigger_output.close();
}
}
