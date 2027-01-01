// Prompt resolution: player bindings, grouping, pad glyph sets, hot swap and
// device changes. Virtual controllers only; no ROM or renderer.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include <SDL.h>

#include "controls/lambo_controls.h"
#include "lambo_prompts.h"
#include "recompinput/input_events.h"
#include "recompinput/players.h"
#include "recompinput/profiles.h"
#include "recompinput/prompt.h"
#include "librecomp/game.hpp"

SDL_Window* window = nullptr;
std::vector<recomp::GameEntry> supported_games;

namespace {
using namespace recompinput;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void detach_virtual(SDL_GameController* controller) {
    if (!controller) return;
    const SDL_JoystickID id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controller));
    remove_controller_state(id);
    SDL_GameControllerClose(controller);
    for (int device = SDL_NumJoysticks() - 1; device >= 0; --device)
        if (SDL_JoystickGetDeviceInstanceID(device) == id) SDL_JoystickDetachVirtual(device);
}

SDL_GameController* attach_virtual(const char* name, Uint16 vendor, Uint16 product) {
    SDL_VirtualJoystickDesc desc{};
    desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    desc.naxes = 6;
    desc.nbuttons = 15;
    desc.vendor_id = vendor;
    desc.product_id = product;
    desc.name = name;
    const int device = SDL_JoystickAttachVirtualEx(&desc);
    require(device >= 0 && SDL_IsGameController(device), std::string("attach ") + name);
    auto* controller = SDL_GameControllerOpen(device);
    require(controller != nullptr, std::string("open ") + name);
    add_controller_state(SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controller)), controller);
    return controller;
}

constexpr GameInput kPortTargets[] = {
    GameInput::A, GameInput::B, GameInput::Z, GameInput::START, GameInput::L, GameInput::R,
    GameInput::DPAD_UP, GameInput::DPAD_DOWN, GameInput::DPAD_LEFT, GameInput::DPAD_RIGHT,
    GameInput::C_UP, GameInput::C_DOWN, GameInput::C_LEFT, GameInput::C_RIGHT};

// The port installs its own controller defaults over RecompFrontend's through
// configure_frontend_input_defaults(); mirror that conversion here.
void apply_port_controller_defaults(int profile) {
    using namespace lambo::controls;
    const Profile defaults = default_profile();
    for (std::size_t target = 0; target < digital_target_count; ++target) {
        profiles::clear_input_binding(profile, kPortTargets[target]);
        std::size_t index = 0;
        for (const auto& binding : defaults.digital[target]) {
            if (const auto* button = std::get_if<ButtonSource>(&binding)) {
                profiles::set_input_binding(profile, kPortTargets[target], index++,
                    InputField::controller_digital(SDL_GameControllerButton(button->button)));
            } else if (const auto* axis = std::get_if<AxisHalfSource>(&binding)) {
                profiles::set_input_binding(profile, kPortTargets[target], index++,
                    InputField::controller_analog(SDL_GameControllerAxis(axis->axis),
                                                  axis->direction == AxisDirection::Positive));
            }
        }
    }
}

// Player one's new keyboard profile is seeded by src/ui/lambo_frontend.cpp.
void seed_port_keyboard_defaults(int profile) {
    for (int input = 0; input < int(GameInput::COUNT); ++input)
        profiles::clear_input_binding(profile, GameInput(input));
    const std::pair<GameInput, SDL_Scancode> keys[] = {
        {GameInput::A, SDL_SCANCODE_X}, {GameInput::B, SDL_SCANCODE_C},
        {GameInput::Z, SDL_SCANCODE_Z}, {GameInput::START, SDL_SCANCODE_RETURN},
        {GameInput::L, SDL_SCANCODE_Q}, {GameInput::R, SDL_SCANCODE_E},
        {GameInput::C_UP, SDL_SCANCODE_I}, {GameInput::C_DOWN, SDL_SCANCODE_K},
        {GameInput::C_LEFT, SDL_SCANCODE_J}, {GameInput::C_RIGHT, SDL_SCANCODE_L},
        {GameInput::X_AXIS_NEG, SDL_SCANCODE_LEFT}, {GameInput::X_AXIS_POS, SDL_SCANCODE_RIGHT},
        {GameInput::Y_AXIS_POS, SDL_SCANCODE_UP}, {GameInput::Y_AXIS_NEG, SDL_SCANCODE_DOWN}};
    for (const auto& [input, key] : keys)
        profiles::set_input_binding(profile, input, 0, InputField::keyboard(key));
    profiles::set_input_binding(profile, GameInput::X_AXIS_NEG, 1, InputField::keyboard(SDL_SCANCODE_A));
    profiles::set_input_binding(profile, GameInput::X_AXIS_POS, 1, InputField::keyboard(SDL_SCANCODE_D));
    profiles::set_input_binding(profile, GameInput::Y_AXIS_POS, 1, InputField::keyboard(SDL_SCANCODE_W));
    profiles::set_input_binding(profile, GameInput::Y_AXIS_NEG, 1, InputField::keyboard(SDL_SCANCODE_S));
    profiles::set_input_binding(profile, GameInput::APPLY_MENU, 0, InputField::keyboard(SDL_SCANCODE_F));
    profiles::set_input_binding(profile, GameInput::BACK_MENU, 0, InputField::keyboard(SDL_SCANCODE_F2));
}

int add_controller_profile(SDL_GameController* controller) {
    const int profile = profiles::add_input_profile(
        "prompt-" + std::to_string(reinterpret_cast<std::uintptr_t>(controller)),
        "Prompt controller", InputDevice::Controller, true);
    profiles::reset_profile_bindings(profile, InputDevice::Controller);
    apply_port_controller_defaults(profile);
    const ControllerGUID guid = profiles::get_guid_from_sdl_controller(controller);
    profiles::add_controller(guid, profile);
    return profile;
}

bool same(const lambo::ui::Prompt& prompt, const char* glyph, const char* name) {
    return prompt.parts.size() == 1 && prompt.parts[0].glyph == glyph && prompt.parts[0].name == name;
}

void check_keyboard_and_grouping() {
    const int profile = profiles::get_sp_keyboard_profile_index();
    seed_port_keyboard_defaults(profile);
    profiles::set_input_profile_for_player(0, profile, InputDevice::Keyboard);

    using recompinput::GameInput;
    auto z = lambo::ui::prompt_for_input(0, GameInput::Z);
    require(same(z, PF_KEYBOARD_Z, "Z"), "default keyboard Z is not Z");
    auto r = lambo::ui::prompt_for_input(0, GameInput::R);
    require(same(r, PF_KEYBOARD_E, "E"), "default keyboard R is not E");
    auto b = lambo::ui::prompt_for_input(0, GameInput::B);
    require(same(b, PF_KEYBOARD_C, "C"), "default keyboard B is not C");
    auto c = lambo::ui::prompt_for_group(0, {GameInput::C_UP, GameInput::C_DOWN, GameInput::C_LEFT, GameInput::C_RIGHT});
    require(same(c, PF_KEYBOARD_IJKL, "IJKL"), "four C directions on IJKL did not group");
    auto stick = lambo::ui::prompt_for_group(0, {GameInput::X_AXIS_NEG, GameInput::X_AXIS_POS, GameInput::Y_AXIS_POS, GameInput::Y_AXIS_NEG});
    require(same(stick, PF_KEYBOARD_ARROWS, "Arrow keys"), "four stick directions on arrow keys did not group");
    auto quick = lambo::ui::quick_race_prompts(0);
    require(same(quick.choose, PF_KEYBOARD_ARROWS, "Arrow keys"), "quick race choose did not show keyboard navigation");
    require(same(quick.start, PF_KEYBOARD_F, "F"), "quick race start did not follow Apply");
    require(same(quick.back, PF_KEYBOARD_F2, "F2"), "quick race back did not follow Back");
    auto fixed = lambo::ui::prompt_for_fixed(0, SDL_SCANCODE_V, SDL_CONTROLLER_BUTTON_BACK);
    require(same(fixed, PF_KEYBOARD_V, "V"), "fixed camera key is not V");
    auto mouse = lambo::ui::prompt_for_mouse(SDL_BUTTON_LEFT);
    require(same(mouse, PF_MOUSE_1, "Left mouse button"), "mouse prompt");

    // Remapping changes the prompt without a restart, and tells cached
    // menu footers to rebuild it.
    const std::uint32_t before_remap = prompts::revision();
    profiles::set_input_binding(profile, GameInput::Z, 0, InputField::keyboard(SDL_SCANCODE_T));
    require(prompts::revision() != before_remap, "remapping did not signal prompt change");
    require(same(lambo::ui::prompt_for_input(0, GameInput::Z), PF_KEYBOARD_T, "T"), "remapped Z did not follow");
    profiles::set_input_binding(profile, GameInput::APPLY_MENU, 0, InputField::keyboard(SDL_SCANCODE_G));
    profiles::set_input_binding(profile, GameInput::BACK_MENU, 0, InputField::keyboard(SDL_SCANCODE_H));
    auto quick_remapped = lambo::ui::quick_race_prompts(0);
    require(same(quick_remapped.choose, PF_KEYBOARD_ARROWS, "Arrow keys"), "quick race choose changed on a game remap");
    require(same(quick_remapped.start, PF_KEYBOARD_G, "G"), "quick race start did not follow an Apply remap");
    require(same(quick_remapped.back, PF_KEYBOARD_H, "H"), "quick race back did not follow a Back remap");
    // Two bindings: the first one for the active device is shown.
    profiles::set_input_binding(profile, GameInput::Z, 0, InputField::controller_digital(SDL_CONTROLLER_BUTTON_A));
    profiles::set_input_binding(profile, GameInput::Z, 1, InputField::keyboard(SDL_SCANCODE_T));
    require(same(lambo::ui::prompt_for_input(0, GameInput::Z), PF_KEYBOARD_T, "T"), "two bindings did not pick the keyboard one");
    // No binding is shown as words, never an empty box or a dead key.
    profiles::clear_input_binding(profile, GameInput::Z);
    auto unbound = lambo::ui::prompt_for_input(0, GameInput::Z);
    require(same(unbound, "", "Not set"), "unbound input is not Not set");

    // Mixed bindings list up to four single glyphs.
    profiles::set_input_binding(profile, GameInput::C_UP, 0, InputField::keyboard(SDL_SCANCODE_E));
    auto mixed = lambo::ui::prompt_for_group(0, {GameInput::C_UP, GameInput::C_DOWN, GameInput::C_LEFT, GameInput::C_RIGHT});
    require(mixed.parts.size() == 4 && mixed.parts[0].glyph == PF_KEYBOARD_E, "mixed C directions did not list four glyphs");

    profiles::reset_profile_bindings(profile, InputDevice::Keyboard);
}

void check_pads() {
    using recompinput::GameInput;
    auto* xbox = attach_virtual("Virtual Xbox", 0x045E, 0x0B12);
    auto* playstation = attach_virtual("Virtual DualSense", 0x054C, 0x0CE6);
    auto* switch_pad = attach_virtual("Virtual Switch Pro", 0x057E, 0x2009);
    auto* unknown = attach_virtual("Virtual Generic", 0x0001, 0x0001);
    const int xbox_profile = add_controller_profile(xbox);
    const int ps_profile = add_controller_profile(playstation);
    const int switch_profile = add_controller_profile(switch_pad);
    const int generic_profile = add_controller_profile(unknown);
    (void)xbox_profile; (void)ps_profile; (void)switch_profile; (void)generic_profile;

    // SDL 2.26.3 recognises virtual pads from their vendor/product ids, so the
    // real lookup is exercised here; no seam is needed for these four.
    prompts::set_controller_type_lookup({});
    require(prompts::glyph_set_for_controller(xbox) == PadGlyphSet::Xbox, "SDL reported Xbox type");
    require(prompts::glyph_set_for_controller(playstation) == PadGlyphSet::PlayStation5, "SDL reported PlayStation type");
    require(prompts::glyph_set_for_controller(switch_pad) == PadGlyphSet::Nintendo, "SDL reported Switch type");
    require(prompts::glyph_set_for_controller(unknown) == PadGlyphSet::Generic, "unknown pad was branded");
    players::set_player_controller(0, xbox);
    players::set_player_controller(0, xbox); // idempotent

    // Default bindings, pad pictures and names.
    auto x_r = lambo::ui::prompt_for_input(0, GameInput::R);
    require(same(x_r, PF_XBOX_RIGHT_TRIGGER, "RT"), "Xbox R prompt");
    auto x_b = lambo::ui::prompt_for_input(0, GameInput::B);
    require(same(x_b, PF_XBOX_B, "B"), "Xbox B prompt");
    auto x_c = lambo::ui::prompt_for_group(0, {GameInput::C_UP, GameInput::C_DOWN, GameInput::C_LEFT, GameInput::C_RIGHT});
    require(same(x_c, PF_ANALOG_R_ANY, "right stick"), "Xbox C group prompt");
    auto x_view = lambo::ui::prompt_for_fixed(0, SDL_SCANCODE_V, SDL_CONTROLLER_BUTTON_BACK);
    require(same(x_view, PF_XBOX_VIEW, "View"), "Xbox fixed Select prompt");
    auto x_z = lambo::ui::prompt_for_input(0, GameInput::Z);
    require(same(x_z, PF_XBOX_LEFT_TRIGGER, "LT"), "Xbox Z prompt");
    auto x_quick = lambo::ui::quick_race_prompts(0);
    require(same(x_quick.choose, PF_DPAD, "D-pad"), "controller quick race choose did not show the D-pad");
    require(same(x_quick.start, PF_XBOX_Y, "Y"), "Xbox quick race start did not follow Apply");
    require(same(x_quick.back, PF_XBOX_X, "X"), "Xbox quick race back did not follow Back");

    // Duplicate axis signs must not look like a four-way stick group.
    const GameInput c_directions[] = {GameInput::C_UP, GameInput::C_DOWN, GameInput::C_LEFT, GameInput::C_RIGHT};
    for (const GameInput input : c_directions)
        profiles::set_input_binding(xbox_profile, input, 0,
            InputField::controller_analog(SDL_CONTROLLER_AXIS_RIGHTX, true));
    auto bad_group = lambo::ui::prompt_for_group(0, {GameInput::C_UP, GameInput::C_DOWN, GameInput::C_LEFT, GameInput::C_RIGHT});
    require(!same(bad_group, PF_ANALOG_R_ANY, "right stick"), "duplicate stick directions grouped as a stick");
    apply_port_controller_defaults(xbox_profile);

    // Hot swap to a PlayStation pad updates every prompt without a reset.
    players::set_player_controller(0, playstation);
    auto ps_r = lambo::ui::prompt_for_input(0, GameInput::R);
    require(same(ps_r, PF_SONY_RIGHT_TRIGGER, "R2"), "PlayStation R prompt");
    auto ps_z = lambo::ui::prompt_for_input(0, GameInput::Z);
    require(same(ps_z, PF_SONY_LEFT_TRIGGER, "L2"), "PlayStation Z prompt");
    auto ps_b = lambo::ui::prompt_for_input(0, GameInput::B);
    require(same(ps_b, PF_SONY_B, "Circle"), "PlayStation B prompt");
    auto ps_view = lambo::ui::prompt_for_fixed(0, SDL_SCANCODE_V, SDL_CONTROLLER_BUTTON_BACK);
    require(same(ps_view, PF_SONY_DUALSENSE_SHARE, "Create"), "PlayStation fixed Select prompt");
    auto ps_c = lambo::ui::prompt_for_group(0, {GameInput::C_UP, GameInput::C_DOWN, GameInput::C_LEFT, GameInput::C_RIGHT});
    require(same(ps_c, PF_ANALOG_R_ANY, "right stick"), "PlayStation C group prompt");

    // Switch face buttons follow the label SDL reports by default.
    players::set_player_controller(0, switch_pad);
    auto sw_r = lambo::ui::prompt_for_input(0, GameInput::R);
    require(same(sw_r, PF_NINTENDO_RIGHT_TRIGGER, "ZR"), "Switch R prompt");
    auto sw_a = lambo::ui::prompt_for_input(0, GameInput::A);
    require(sw_a.parts.size() == 1 && sw_a.parts[0].name == "A", "Switch A name");
    require(sw_a.parts[0].glyph == PF_GAMEPAD_B, "Switch A glyph must be the right button (south alias A)");
    auto sw_minus = lambo::ui::prompt_for_fixed(0, SDL_SCANCODE_V, SDL_CONTROLLER_BUTTON_BACK);
    require(same(sw_minus, PF_NINTENDO_MINUS, "Minus"), "Switch fixed Select prompt");

    // Unknown pads use generic face buttons by position, never a guessed brand.
    players::set_player_controller(0, unknown);
    auto gen_a = lambo::ui::prompt_for_input(0, GameInput::A);
    require(same(gen_a, PF_GAMEPAD_A, "A"), "generic A prompt");
    auto gen_back = lambo::ui::prompt_for_fixed(0, SDL_SCANCODE_V, SDL_CONTROLLER_BUTTON_BACK);
    require(same(gen_back, PF_GAMEPAD_SELECT, "Select"), "generic Select prompt");

    // The test seam can stand in for a virtual pad whose type SDL does not know.
    prompts::set_icon_style(prompts::ButtonIconStyle::Automatic);
    prompts::set_controller_type_lookup([](SDL_GameController*) { return PadGlyphSet::N64; });
    require(prompts::glyph_set_for_controller(unknown) == PadGlyphSet::N64, "controller type seam was ignored");
    prompts::set_controller_type_lookup({});
    // Brand override changes the pictures for the same pad.
    prompts::set_icon_style(prompts::ButtonIconStyle::Xbox);
    players::set_player_controller(0, playstation);
    require(same(lambo::ui::prompt_for_input(0, GameInput::R), PF_XBOX_RIGHT_TRIGGER, "RT"),
            "brand override did not force Xbox");
    prompts::set_icon_style(prompts::ButtonIconStyle::Automatic);

    // Disconnect falls back to the keyboard, and a shared player follows the
    // last real device without stick drift switching the pictures.
    detach_virtual(playstation);
    players::set_player_controller(0, nullptr);
    profiles::set_input_profile_for_player(0, profiles::get_sp_keyboard_profile_index(), InputDevice::Keyboard);
    auto after_leave = lambo::ui::prompt_for_input(0, GameInput::R);
    require(same(after_leave, PF_KEYBOARD_R, "R"), "disconnect did not fall back to the keyboard");

    players::set_player_controller(0, xbox);
    profiles::set_input_profile_for_player(0, profiles::get_sp_keyboard_profile_index(), InputDevice::Keyboard);
    auto& player = const_cast<Player&>(players::get_player(0));
    SDL_Event key{};
    key.type = SDL_KEYDOWN;
    key.key.keysym.scancode = SDL_SCANCODE_E;
    // A controller-only player with a stale keyboard profile must not flip to
    // keyboard prompts on a key press.
    require(!player.keyboard_enabled, "controller player unexpectedly has keyboard enabled");
    prompts::note_event(key);
    require(same(lambo::ui::prompt_for_input(0, GameInput::Z), PF_XBOX_LEFT_TRIGGER, "LT"),
            "controller-only player with a keyboard profile flipped to keyboard prompts");
    const bool had_keyboard = player.keyboard_enabled;
    player.keyboard_enabled = true;
    prompts::note_event(key);
    require(same(lambo::ui::prompt_for_input(0, GameInput::Z), PF_KEYBOARD_Q, "Q"),
            "keyboard event did not switch the shared player to keyboard");
    SDL_Event drift{};
    drift.type = SDL_CONTROLLERAXISMOTION;
    drift.caxis.which = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(xbox));
    drift.caxis.axis = SDL_CONTROLLER_AXIS_LEFTX;
    drift.caxis.value = 2000;
    prompts::note_event(drift);
    require(same(lambo::ui::prompt_for_input(0, GameInput::Z), PF_KEYBOARD_Q, "Q"),
            "stick drift switched prompts back to the pad");
    SDL_Event mouse_move{};
    mouse_move.type = SDL_MOUSEMOTION;
    prompts::note_event(mouse_move);
    require(same(lambo::ui::prompt_for_input(0, GameInput::Z), PF_KEYBOARD_Q, "Q"),
            "mouse movement changed the prompt device");
    SDL_Event push = drift;
    push.caxis.value = 20000;
    prompts::note_event(push);
    require(same(lambo::ui::prompt_for_input(0, GameInput::Z), PF_XBOX_LEFT_TRIGGER, "LT"),
            "a clear stick push did not switch back to the pad");
    SDL_Event key2 = key;
    prompts::note_event(key2);
    auto keyboard_z = lambo::ui::prompt_for_input(0, GameInput::Z);
    require(same(keyboard_z, PF_KEYBOARD_Q, "Q"), "keyboard did not win over the pad again");
    // A modifier key that is also a default binding (Left Shift is Back) counts
    // as keyboard use.
    SDL_Event shift = key;
    shift.key.keysym.scancode = SDL_SCANCODE_LSHIFT;
    prompts::note_event(shift);
    require(same(lambo::ui::prompt_for_input(0, GameInput::B), (std::string("L") + PF_KEYBOARD_SHIFT).c_str(), "Left Shift"),
            "Left Shift did not count as keyboard use");
    player.keyboard_enabled = had_keyboard;

    detach_virtual(xbox);
    detach_virtual(switch_pad);
    detach_virtual(unknown);
}

void check_real_vendor_detection() {
    // Steam Deck and the documented generic N64 adapter use vendor/product ids.
    auto* steam = attach_virtual("Virtual Steam Deck", 0x28DE, 0x1205);
    auto* n64 = attach_virtual("Virtual N64", 0x0079, 0x0006);
    prompts::set_controller_type_lookup({});
    require(prompts::glyph_set_for_controller(steam) == PadGlyphSet::Steam, "Steam Deck vendor/product was not Steam");
    require(prompts::glyph_set_for_controller(n64) == PadGlyphSet::N64, "N64 vendor/product was not N64");
    detach_virtual(steam);
    detach_virtual(n64);
}
} // namespace

int main() {
    try {
        for (const char* backend : {SDL_HINT_JOYSTICK_HIDAPI, SDL_HINT_JOYSTICK_RAWINPUT,
                                    SDL_HINT_XINPUT_ENABLED, SDL_HINT_DIRECTINPUT_ENABLED})
            SDL_SetHintWithPriority(backend, "0", SDL_HINT_OVERRIDE);
        SDL_SetHintWithPriority(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT, "0x0001/0x0001", SDL_HINT_OVERRIDE);
        require(SDL_Init(SDL_INIT_GAMECONTROLLER) == 0, "SDL input init");
        const auto path = std::filesystem::temp_directory_path() / "lambo-prompts-test-missing.json";
        std::filesystem::remove(path);
        profiles::load_controls_config(path);
        players::set_player_count_range(1, 4);
        players::set_single_player_mode(false);
        playerassignment::start();
        playerassignment::add_keyboard_player();
        playerassignment::commit_player_assignment();
        profiles::set_input_profile_for_player(0, profiles::get_sp_keyboard_profile_index(), InputDevice::Keyboard);

        check_keyboard_and_grouping();
        check_pads();
        check_real_vendor_detection();
        prompts::reset_for_tests();
        SDL_Quit();
        std::cout << "PASS prompt resolver, grouping, pad sets, hot swap and disconnect\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
