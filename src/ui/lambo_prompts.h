#pragma once
// Turns the player's Controls bindings and connected device into finished
// prompts for the port's own screens. docs/controllers.md.
#include <cstdint>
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

// The replay's keys for the N64 D-pad.
struct ViewerKey { SDL_Scancode key; std::uint16_t button; recompinput::GameInput input; };
inline constexpr ViewerKey kViewerKeys[]{
    {SDL_SCANCODE_T, 0x0800, recompinput::GameInput::DPAD_UP}, {SDL_SCANCODE_G, 0x0400, recompinput::GameInput::DPAD_DOWN},
    {SDL_SCANCODE_F, 0x0200, recompinput::GameInput::DPAD_LEFT}, {SDL_SCANCODE_H, 0x0100, recompinput::GameInput::DPAD_RIGHT}};
Prompt prompt_for_viewer_keys(std::uint16_t buttons); // any of the four

ShowroomPrompts showroom_prompts(int player);
QuickRacePrompts quick_race_prompts(int player);
PitPrompts pit_prompts(int player);

// Reads the Button icons choice from the General page and applies it.
void apply_prompt_icon_style();
// Refreshes the settings descriptions that name Select, V, the C buttons or R.
void refresh_prompt_descriptions();

} // namespace lambo::ui
