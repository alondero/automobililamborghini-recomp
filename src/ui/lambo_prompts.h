#pragma once
// Turns the player's Controls bindings and connected device into finished
// prompts for the port's own screens. docs/controllers.md.
#include <initializer_list>
#include <string>

#include <SDL.h>

#include "lambo_prompt.h"
#include "recompinput/input_types.h"

namespace lambo::ui {

Prompt prompt_for_input(int player, recompinput::GameInput input);
Prompt prompt_for_group(int player, std::initializer_list<recompinput::GameInput> inputs);
Prompt prompt_for_fixed(int player, SDL_Scancode keyboard_key, SDL_GameControllerButton controller_button);
Prompt prompt_for_mouse(int button);

ShowroomPrompts showroom_prompts(int player);
QuickRacePrompts quick_race_prompts(int player);
PitPrompts pit_prompts(int player);

// Reads the Button icons choice from the General page and applies it.
void apply_prompt_icon_style();
// Refreshes the settings descriptions that name Select, V, the C buttons or R.
void refresh_prompt_descriptions();

} // namespace lambo::ui
