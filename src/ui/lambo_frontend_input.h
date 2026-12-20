#pragma once
#include "controls/lambo_controls.h"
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
void import_frontend_profiles();
void save_frontend_preferences();
lambo::controls::EvaluatedState sample_frontend_pedals();
}
