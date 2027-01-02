#pragma once
#include "controls/lambo_controls.h"
#include <cstdint>
#include <mutex>
union SDL_Event;
namespace lambo::ui {
// Frontend contexts and profiles are mutable on the presentation thread. The
// main-thread SDL/event/input pump takes this lock before touching them. Guest
// callbacks consume published snapshots and do not enter UI state.
std::recursive_mutex& frontend_mutex();
void create_frontend_driving_settings();
void sample_frontend_driving_assists();
void driving_sensor_event(const SDL_Event& event);
void configure_frontend_input_defaults();
// Publishes this player's right stick to the camera. True while the camera owns
// the stick, so the caller must hide it from the N64 button bindings.
bool sample_frontend_camera(int player);
// The D-pad of the replay and the photo mode on a keyboard, where nothing is bound to it.
std::uint16_t sample_viewer_keys();
// Takes the view button (Select, or V on a keyboard) during a race. True when the
// event is used up and must not reach the settings menu.
bool handle_camera_event(const SDL_Event& event);
// Who gets an event, in the order that main.cpp applies. `started` is false until
// the game runs. The camera comes before the menu toggle that Select is bound to.
enum class EventRoute { Frontend, Used, ToggleSettings, OpenSettings };
EventRoute route_event(const SDL_Event& event, bool started, bool overlay_open);
// Once per controls-framework.json: gives saved profiles whose handbrake is only
// on the right stick the left-stick button that new profiles have.
void ensure_handbrake_binding();
// Player one's keyboard profile owns keyboard menu actions because SDL key events
// carry no device identity. Missing pre-fix bindings and exact F15/F16/F17 stock
// bindings are repaired; custom bindings are preserved.
void ensure_keyboard_menu_bindings();
// Rewrites a physical key to the canonical menu-action key it is bound to, or
// neutralizes unbound canonical menu keys so they cannot bypass the binding.
void translate_keyboard_menu_event(SDL_Event& event);
// Call on the SDL main thread after controller initialization and before assigning players.
void load_controller_mappings();
// Call after SDL controller initialization and profile loading, before polling.
void initialize_frontend_controllers();
// Takes SDL_CONTROLLERDEVICEADDED and SDL_CONTROLLERDEVICEREMOVED. Until the player
// assigns devices in Controls, player one uses a connected controller, or the
// keyboard when there is none. After that, a controller returns to its own player.
void handle_controller_device_event(const SDL_Event& event);
void import_frontend_profiles();
void save_frontend_preferences();
lambo::controls::EvaluatedState sample_frontend_pedals();
}
