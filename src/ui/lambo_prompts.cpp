#include "lambo_prompts.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "recompinput/recompinput.h"
#include "recompinput/prompt.h"
#include "recompui/config.h"

namespace lambo::ui {
namespace {

Prompt convert_prompt(const recompinput::prompts::Prompt& source) {
    Prompt result;
    result.parts.reserve(source.size());
    for (const auto& part : source) {
        result.parts.push_back({part.glyph, !part.font.empty(), part.text});
    }
    if (result.parts.empty()) result.parts.push_back({"", false, "Not set"});
    return result;
}

struct GroupPart {
    std::string glyph;
    bool prompt_font = true;
    std::string name;
};

Prompt make_prompt(std::vector<GroupPart> parts) {
    Prompt result;
    for (auto& part : parts) result.parts.push_back({std::move(part.glyph), part.prompt_font, std::move(part.name)});
    return result;
}

int axis_of(const recompinput::InputField& field) {
    return field.input_type == recompinput::InputType::ControllerAnalog ? std::abs(field.input_id) - 1 : -1;
}

bool all_keyboard_arrows(const std::vector<recompinput::InputField>& fields) {
    std::multiset<int> keys;
    for (const auto& field : fields) {
        if (field.input_type != recompinput::InputType::Keyboard) return false;
        keys.insert(field.input_id);
    }
    return keys == std::multiset<int>{SDL_SCANCODE_LEFT, SDL_SCANCODE_UP, SDL_SCANCODE_RIGHT, SDL_SCANCODE_DOWN};
}

bool all_keyboard_set(const std::vector<recompinput::InputField>& fields,
                      std::initializer_list<SDL_Scancode> expected) {
    std::multiset<int> keys;
    for (const auto& field : fields) {
        if (field.input_type != recompinput::InputType::Keyboard) return false;
        keys.insert(field.input_id);
    }
    std::multiset<int> wanted;
    for (auto key : expected) wanted.insert(key);
    return keys == wanted;
}

bool all_stick_axis(const std::vector<recompinput::InputField>& fields, SDL_GameControllerAxis low, SDL_GameControllerAxis high) {
    int low_neg = 0, low_pos = 0, high_neg = 0, high_pos = 0;
    for (const auto& field : fields) {
        if (field.input_type != recompinput::InputType::ControllerAnalog) return false;
        const int axis = axis_of(field);
        const bool positive = field.input_id > 0;
        if (axis == low) {
            if (positive) ++low_pos;
            else ++low_neg;
        } else if (axis == high) {
            if (positive) ++high_pos;
            else ++high_neg;
        } else {
            return false;
        }
    }
    return low_neg > 0 && low_pos > 0 && high_neg > 0 && high_pos > 0;
}

std::string setting_choice_text(const char* page_id, const char* option_id) {
    auto& page = recompui::config::get_config(page_id);
    if (!page.has_option(option_id)) return "";
    const uint32_t value = std::get<uint32_t>(page.get_option_value(option_id));
    const auto& schema = page.get_config_schema();
    const auto& option = schema.options.at(schema.options_by_id.at(option_id));
    for (const auto& entry : std::get<recomp::config::ConfigOptionEnum>(option.variant).options) {
        if (entry.value == value) return entry.name;
    }
    return "";
}

void set_description(const char* page_id, const char* option_id, const std::string& text) {
    auto& page = recompui::config::get_config(page_id);
    if (!page.has_option(option_id)) return;
    const auto& schema = page.get_config_schema();
    const auto& option = schema.options.at(schema.options_by_id.at(option_id));
    if (option.description != text) page.update_option_description(option_id, text);
}

} // namespace

Prompt prompt_for_input(int player, recompinput::GameInput input) {
    return convert_prompt(recompinput::prompts::for_input(player, input));
}

Prompt prompt_for_group(int player, std::initializer_list<recompinput::GameInput> inputs) {
    std::vector<recompinput::InputField> fields;
    std::vector<bool> found;
    fields.reserve(inputs.size());
    found.reserve(inputs.size());
    for (recompinput::GameInput input : inputs) {
        bool has = false;
        fields.push_back(recompinput::prompts::active_binding_for_player(player, input, &has));
        found.push_back(has);
    }
    const bool any = std::any_of(found.begin(), found.end(), [](bool value) { return value; });
    if (!any) return prompt_from_name("Not set");

    const bool stick = found.size() == 4 &&
        std::all_of(found.begin(), found.end(), [](bool value) { return value; });
    if (stick && all_stick_axis(fields, SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY))
        return make_prompt({{PF_ANALOG_R_ANY, true, "right stick"}});
    if (stick && all_stick_axis(fields, SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY))
        return make_prompt({{PF_ANALOG_L_ANY, true, "left stick"}});
    if (stick && all_keyboard_arrows(fields))
        return make_prompt({{PF_KEYBOARD_ARROWS, true, "Arrow keys"}});
    if (stick && all_keyboard_set(fields, {SDL_SCANCODE_W, SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_D}))
        return make_prompt({{PF_KEYBOARD_WASD, true, "WASD"}});
    if (stick && all_keyboard_set(fields, {SDL_SCANCODE_I, SDL_SCANCODE_J, SDL_SCANCODE_K, SDL_SCANCODE_L}))
        return make_prompt({{PF_KEYBOARD_IJKL, true, "IJKL"}});

    const recompinput::PadGlyphSet glyph_set = recompinput::prompts::glyph_set_for_player(player);
    Prompt result;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        const Prompt part = found[std::size_t(i)] ? convert_prompt(recompinput::prompts::for_field(fields[i], glyph_set))
                                                  : prompt_from_name("Not set");
        for (const PromptPart& candidate : part.parts) {
            const bool duplicate = std::any_of(result.parts.begin(), result.parts.end(), [&](const PromptPart& already) {
                return already.glyph == candidate.glyph && already.name == candidate.name &&
                       already.prompt_font == candidate.prompt_font;
            });
            if (!duplicate) result.parts.push_back(candidate);
        }
    }
    if (result.parts.empty()) result.parts.push_back({"", false, "Not set"});
    return result;
}

Prompt prompt_for_fixed(int player, SDL_Scancode keyboard_key, SDL_GameControllerButton controller_button) {
    return convert_prompt(recompinput::prompts::for_fixed(player, keyboard_key, controller_button));
}

Prompt prompt_for_mouse(int button) {
    return convert_prompt(recompinput::prompts::for_mouse(button));
}

Prompt prompt_for_viewer_keys(std::uint16_t buttons) {
    const bool keyboard = recompinput::prompts::active_device_for_player(0) == recompinput::InputDevice::Keyboard;
    Prompt out;
    for (const ViewerKey& key : kViewerKeys) {
        if (!(key.button & buttons)) continue;
        const Prompt one = keyboard ? prompt_for_fixed(0, key.key, SDL_CONTROLLER_BUTTON_INVALID) : prompt_for_input(0, key.input);
        out.parts.insert(out.parts.end(), one.parts.begin(), one.parts.end());
    }
    return out;
}

ShowroomPrompts showroom_prompts(int player) {
    return {
        .look = prompt_for_group(player, {recompinput::GameInput::C_UP, recompinput::GameInput::C_DOWN,
                                          recompinput::GameInput::C_LEFT, recompinput::GameInput::C_RIGHT}),
        .close_up = prompt_for_input(player, recompinput::GameInput::Z),
        .rev = prompt_for_input(player, recompinput::GameInput::R),
        .back = prompt_for_input(player, recompinput::GameInput::B),
    };
}

QuickRacePrompts quick_race_prompts(int player) {
    return {
        // Quick race always moves with arrow keys or the controller D-pad
        // (RecompFrontend menu navigation), not the Controls C directions.
        .choose = convert_prompt(recompinput::prompts::for_navigation(player)),
        .start = prompt_for_input(player, recompinput::GameInput::APPLY_MENU),
        .back = prompt_for_input(player, recompinput::GameInput::BACK_MENU),
    };
}

PitPrompts pit_prompts(int player) {
    return {
        .fuel = prompt_for_input(player, recompinput::GameInput::Y_AXIS_POS),
        .tires = prompt_for_group(player, {recompinput::GameInput::X_AXIS_NEG, recompinput::GameInput::X_AXIS_POS,
                                           recompinput::GameInput::Y_AXIS_POS, recompinput::GameInput::Y_AXIS_NEG}),
    };
}

void apply_prompt_icon_style() {
    const std::string name = setting_choice_text("general", "button_icons");
    recompinput::prompts::ButtonIconStyle style = recompinput::prompts::ButtonIconStyle::Automatic;
    if (name == "Xbox") style = recompinput::prompts::ButtonIconStyle::Xbox;
    else if (name == "PlayStation") style = recompinput::prompts::ButtonIconStyle::PlayStation;
    else if (name == "Nintendo") style = recompinput::prompts::ButtonIconStyle::Nintendo;
    else if (name == "N64") style = recompinput::prompts::ButtonIconStyle::N64;
    recompinput::prompts::set_icon_style(style);
}

void refresh_prompt_descriptions() {
    using recompinput::GameInput;
    const Prompt view = prompt_for_fixed(0, SDL_SCANCODE_V, SDL_CONTROLLER_BUTTON_BACK);
    const std::string view_name = prompt_plain(view);
    const Prompt toggle = prompt_for_input(0, GameInput::TOGGLE_MENU);
    const std::string toggle_name = prompt_plain(toggle);
    const Prompt c_group = prompt_for_group(0, {GameInput::C_UP, GameInput::C_DOWN, GameInput::C_LEFT, GameInput::C_RIGHT});
    const std::string c_name = prompt_plain(c_group);
    const Prompt rev = prompt_for_input(0, GameInput::R);
    const std::string rev_name = prompt_plain(rev);
    const Prompt left_ctrl = convert_prompt(recompinput::prompts::for_field(
        recompinput::InputField::keyboard(SDL_SCANCODE_LCTRL), recompinput::PadGlyphSet::Keyboard));
    const Prompt r_key = convert_prompt(recompinput::prompts::for_field(
        recompinput::InputField::keyboard(SDL_SCANCODE_R), recompinput::PadGlyphSet::Keyboard));
    const std::string restart_chord = prompt_plain(left_ctrl) + " + " + prompt_plain(r_key);
    const bool keyboard_active =
        recompinput::prompts::active_device_for_player(0) == recompinput::InputDevice::Keyboard;

    set_description("driving-controls", "camera_view_button",
        "During a race, " + view_name + " steps through the views: in car, close, far, high and wide. "
        "To open this menu from a race, pause first" +
        (keyboard_active ? ", or press " + toggle_name : std::string{}) + ".<br/><br/>"
        "Off makes " + view_name + " open this menu at any time.");
    set_description("driving-controls", "camera_stick",
        "Look around the car with the right stick during races. Off gives the right stick back to the "
        "C-button directions; your Controls show them as " + c_name + ".<br/><br/>"
        "The handbrake also has its own button; see Controls. A right stick that you drive with in Controls keeps that use.");
    set_description("enhancements", "camera_extra_views",
        "Adds two low views to the ones that " + view_name + " steps through. They come after the wide view.");
    set_description("enhancements", "showroom",
        "Modern shows the car on a turntable in a lit hall, with its figures. Turn the camera with " + c_name +
        " or the mouse, and rev the engine with " + rev_name + ".");
    set_description("enhancements", "quick_restart",
        "Adds RESTART to the pause menu of every race and RACE AGAIN to the results of a single race. "
        + restart_chord + " restarts at once on a keyboard. "
        "In the original game only a championship race has RESTART.");
}

} // namespace lambo::ui
