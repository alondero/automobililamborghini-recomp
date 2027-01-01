#include "lambo_ui.h"
#include "lambo_frontend_input.h"
#include "lambo_frontend_settings.h"
#include "lambo_launcher_menu.h"
#include "lambo_frontend_overlay.h"
#include "lambo_settings_prompts.h"
#include "lambo_config.h"
#include "lambo_native_options.h"
#include "lambo_mods.h"
#include "lambo_startup.h"
#include "lambo_touch_steering.h"
#include "lambo_reset.h"
#include "lambo_wdc_setup.h"
#include "lambo_achievements_ui.h"
#include "lambo_perf_overlay.h"
#include "lambo_championship_page.h"
#include "lambo_ghosts_page.h"
#include "lambo_paint_shop_page.h"
#include "lambo_quick_race_page.h"
#include "lambo_race_hud.h"
#include "lambo_replay_overlay.h"
#include "lambo_prompts.h"
#include "lambo_showroom_overlay.h"
#include "lambo_texture_pack_ui.h"
#include "lambo_wdc_track.h"
#include "lambo_rt_shadow_feedback.h"
#include "composites/ui_mod_menu.h"
#include "elements/ui_icon_button.h"
#include "recompui/recompui.h"
#include "recompui/config.h"
#include "recompui/program_config.h"
#include "recompinput/input_events.h"
#include "recompinput/profiles.h"
#include "librecomp/game.hpp"
#include "rt64_render_hooks.h"
#include <atomic>
#include <optional>
#include "lambo_frontend_acceptance.h"

// RecompFrontend's host contract. The renderer remains the port's RT64 context.
SDL_Window* window = nullptr;
std::vector<recomp::GameEntry> supported_games;
void init_hook(plume::RenderInterface*, plume::RenderDevice*);
void draw_hook(plume::RenderCommandList*, plume::RenderFramebuffer*);
void deinit_hook();

namespace lambo::ui {
std::recursive_mutex& frontend_mutex() { static std::recursive_mutex mutex; return mutex; }

namespace {
std::atomic<bool> ready{false};
std::atomic<bool> settings_refresh_requested{false};
std::mutex mod_error_mutex;
std::string mod_error;
OverlayCaptureGate overlay;
lambo::StartupController* startup = nullptr;
recompui::IconButton* reset_button = nullptr;
recompui::IconButton* quit_button = nullptr;
recompui::IconButton* quick_race_button = nullptr;

recompui::ModToggleNoticeProvider mod_toggle_notice_provider() {
    return [](const recomp::mods::ModDetails& details) {
        (void)details;
#if defined(__ANDROID__)
        if (details.mod_id == "lambo_jp_weather") {
            return std::string("JP weather is known to crash during startup on the tested SM-T720.");
        }
#endif
        return std::string{};
    };
}

void create_frontend_mods_tab() {
    using namespace recompui;
    create_achievements_tab();
    const auto notice_provider = mod_toggle_notice_provider();
#if defined(__ANDROID__)
    // The native launcher owns Android's ROM picker; the WDC row is desktop-only here.
    recompui::config::create_tab(recompui::config::mods::tab_name, recompui::config::mods::id,
        [notice_provider](ContextId context, Element* parent) {
            context.create_element<ModMenu>(parent, std::vector<BuiltinMod>{}, notice_provider);
        });
    recompui::update_mod_list(false);
#else
    recompui::config::create_tab(recompui::config::mods::tab_name, recompui::config::mods::id,
        [notice_provider](ContextId context, Element* parent) {
            context.create_element<ModMenu>(parent,
                std::vector<BuiltinMod>{
#if !defined(__PROSPERO__)
                    create_texture_pack_entry(),
#endif
                    create_wdc_mod_entry()}, notice_provider);
        });
#endif
}

void create_settings_header() {
    using namespace recompui;
    auto context = recompui::config::get_config_context_id();
    context.open();
    auto* right = recompui::config::get_config_modal()->get_header()->get_right();
    // Own this port's header actions so their visual and navigation order agree.
    right->clear_children();
    quick_race_button = context.create_element<IconButton>(right, "icons/Flag.svg", ButtonStyle::Basic);
    // Settings with unsaved changes ask first and stay open.
    quick_race_button->add_pressed_callback([] { if (recompui::config::close()) open_quick_race(QuickRaceFrom::Settings); });
    context.create_element<IconButton>(right, "icons/Cup.svg", ButtonStyle::Basic)->add_pressed_callback([] {
        if (recompui::config::close()) open_championship(QuickRaceFrom::Settings);
    });
    context.create_element<IconButton>(right, "icons/Spray.svg", ButtonStyle::Basic)->add_pressed_callback([] {
        if (recompui::config::close()) open_paint_shop(QuickRaceFrom::Settings);
    });
    context.create_element<IconButton>(right, "icons/Ghost.svg", ButtonStyle::Basic)->add_pressed_callback([] {
        if (recompui::config::close()) open_ghosts(QuickRaceFrom::Settings);
    });
    reset_button = context.create_element<IconButton>(right, "icons/Reset.svg", ButtonStyle::Basic);
    reset_button->set_enabled(ultramodern::is_game_started());
    reset_button->add_pressed_callback([] {
        if (!ultramodern::is_game_started()) return;
        open_choice_prompt("Reset game?",
            "Return to the title screen? Unsaved progress and unapplied settings will be lost.",
            "Reset", "Cancel", [] {
                recompui::config::get_general_config().revert_temp_config();
                recompui::config::get_graphics_config().revert_temp_config();
                recompui::config::close();
                // The shared prompt hides itself after this callback returns.
                lambo_reset_request();
            }, [] {},
            ButtonStyle::Danger, ButtonStyle::Tertiary);
    });
    auto* quit = context.create_element<IconButton>(right, "icons/Quit.svg", ButtonStyle::Basic);
    quit_button = quit;
    quit->add_pressed_callback([] {
        if (ultramodern::is_game_started()) {
            open_quit_game_prompt();
        } else {
            // Use the host's safe exit path while runtime/render threads live.
            SDL_Event event{};
            event.type = SDL_QUIT;
            SDL_PushEvent(&event);
        }
    });
    auto* close = context.create_element<IconButton>(right, "icons/X.svg", ButtonStyle::Basic);
    close->add_pressed_callback([] { recompui::config::close(); });
    context.close();
}

void request(Page page) {
    overlay.request(page);
}

void initialize(plume::RenderInterface* interface, plume::RenderDevice* device) {
    std::lock_guard lock(frontend_mutex());
    auto& graphics = recompui::config::get_graphics_config();
    const bool samples = device->getCapabilities().sampleLocations;
    graphics.update_option_disabled("msaa_option", !samples);
    if (samples) {
        const auto counts = device->getSampleCountsSupported(plume::RenderFormat::R8G8B8A8_UNORM) &
                            device->getSampleCountsSupported(plume::RenderFormat::D32_FLOAT);
        using AA = ultramodern::renderer::Antialiasing;
        graphics.update_enum_option_disabled("msaa_option", uint32_t(AA::MSAA2X), !(counts & plume::RenderSampleCount::Bits::COUNT_2));
        graphics.update_enum_option_disabled("msaa_option", uint32_t(AA::MSAA4X), !(counts & plume::RenderSampleCount::Bits::COUNT_4));
        graphics.update_enum_option_disabled("msaa_option", uint32_t(AA::MSAA8X), !(counts & plume::RenderSampleCount::Bits::COUNT_8));
        uint32_t supported = 0;
        if (counts & plume::RenderSampleCount::Bits::COUNT_2) supported |= 1u << uint32_t(AA::MSAA2X);
        if (counts & plume::RenderSampleCount::Bits::COUNT_4) supported |= 1u << uint32_t(AA::MSAA4X);
        if (counts & plume::RenderSampleCount::Bits::COUNT_8) supported |= 1u << uint32_t(AA::MSAA8X);
        lambo::native_options::set_supported_antialiasing(supported);
    }
    SDL_DisplayMode display{};
    if (SDL_GetCurrentDisplayMode(SDL_GetWindowDisplayIndex(window), &display) == 0) {
        recompui::config::graphics::update_refresh_rate(display.refresh_rate);
        lambo::native_options::set_display_size(display.w, display.h);
    }
    init_hook(interface, device);
    create_settings_header();
    ready.store(true, std::memory_order_release);
}

void render(plume::RenderCommandList* commands, plume::RenderFramebuffer* framebuffer) {
    std::lock_guard lock(frontend_mutex());
    tick_wdc_setup();
    tick_texture_pack();
    tick_achievements_ui();
    tick_race_hud();
    tick_replay();
    tick_showroom();
    const auto ensure_game = [] { return ultramodern::is_game_started() || (startup && !wdc_setup_busy() && startup->request_play()); };
    tick_quick_race(ensure_game);
    tick_championship(ensure_game);
    tick_paint_shop();
    tick_ghosts();
    tick_perf_overlay();
    if (lambo::wdc::take_baseline_warning()) {
        recompui::open_notification("World Driver Championship track unavailable",
            "Circuit 1’s data changed before the race. The game loaded the stock circuit.");
    }
    // Renderer queue threads post decline reasons here; this render callback is
    // the thread that owns recompui state. Retain a notice locally while another
    // modal is open rather than cancelling that modal.
    static std::optional<lambo::rt::ShadowFeedback> rt_shadow_feedback;
    if (!rt_shadow_feedback) rt_shadow_feedback = lambo::rt::shadow_feedback_take();
    if (rt_shadow_feedback && show_ray_traced_shadow_feedback(rt_shadow_feedback->message)) {
        rt_shadow_feedback.reset();
    }
    if (reset_button != nullptr) reset_button->set_enabled(ultramodern::is_game_started());
    // The runtime invokes its error callback before resetting its game status.
    // Wait for that reset before offering mod changes and an explicit retry.
    if (!ultramodern::is_game_started()) {
        std::string error;
        { std::lock_guard error_lock(mod_error_mutex); error.swap(mod_error); }
        if (!error.empty()) {
            if (startup) startup->start_failed();
            recompui::show_context(recompui::get_launcher_context_id(), "");
            recompui::config::open();
            recompui::config::set_tab("mods");
            recompui::update_mod_list(false);
            recompui::open_info_prompt("Unable to start with these mods",
                error + "\n\nDisable or update the incompatible package in the Mods tab, then choose Play again.",
                "OK", {}, recompui::ButtonStyle::Tertiary);
        }
    }
    const OverlayRequest action = overlay.take_request();
    const bool input_refresh = settings_refresh_requested.exchange(false, std::memory_order_acq_rel);
    // The Graphics load callback runs only in config::finalize(), not on open.
    // Force a check before opens/page changes. Visible clean pages use the
    // port revision to skip schema work; pending edits still refresh each draw.
    if (input_refresh || action.kind == OverlayRequestKind::Page || recompui::is_context_capturing_input())
        refresh_frontend_settings(input_refresh || action.kind == OverlayRequestKind::Page);
    if (action.kind == OverlayRequestKind::Close) {
        // The render callback does not own a ContextId opened through the
        // thread-local ContextId API, so try_close_current_context() cannot
        // dismiss the modal here. Close the config modal explicitly and hide
        // any nested context (for example the player-assignment prompt).
        // A dirty confirmation-backed tab may open Apply/Discard instead of
        // closing. Do not hide that prompt; it is the only path that can
        // resolve the pending edit. For a clean modal, remove any nested
        // context after the config close succeeds.
        if (recompui::config::close()) recompui::hide_all_contexts();
    }
    else if (action.kind == OverlayRequestKind::Page) {
        const auto page = action.page;
        if (page == Page::Home) recompui::show_context(recompui::get_launcher_context_id(), "");
        else {
            recompui::config::open();
            const char* id = "general";
            switch (page) {
            case Page::Graphics: id = "graphics"; break;
            case Page::Enhancements: id = "enhancements"; break;
            case Page::Controls: id = recompui::config::controls::id.c_str(); break;
            // Pedals merged into the Driving tab, so the historical Haptics
            // route is now an alias onto it rather than a separate destination.
            case Page::Haptics: id = "driving-controls"; break;
            case Page::Mods: id = "mods"; break;
            case Page::Achievements: id = achievements_tab_id; break;
            default: break;
            }
            recompui::config::set_tab(id);
        }
    }
    draw_hook(commands, framebuffer);
    tick_frontend_acceptance(reset_button, quit_button, quick_race_button);
    overlay.publish_context_capture(recompui::is_context_capturing_input());
}

void deinitialize() {
    std::lock_guard lock(frontend_mutex());
    shutdown_wdc_setup();
    shutdown_texture_pack();
    shutdown_achievements_ui();
    shutdown_perf_overlay();
    shutdown_race_hud();
    shutdown_replay();
    shutdown_showroom();
    shutdown_quick_race();
    shutdown_championship();
    shutdown_paint_shop();
    shutdown_ghosts();
    ready.store(false, std::memory_order_release);
    overlay.publish_context_capture(false);
    deinit_hook();
    reset_button = nullptr;
    quit_button = nullptr;
    quick_race_button = nullptr;
}
}

void set_window(SDL_Window* value) { window = value; }
void set_startup_controller(lambo::StartupController* value) { startup = value; }

void install_render_hooks() {
    // Guest UI imports must resolve even for headless runs. The Mods tab only
    // creates the manager; it does not register the mod-facing UI functions.
    recompui::register_ui_exports();
    recompui::programconfig::set_program_name("Automobili Lamborghini Recompiled");
    recompui::programconfig::set_program_id(u8"LamborghiniRecomp");
    recompui::register_primary_font("LatoLatin-Regular.ttf", "LatoLatin");
    recompui::register_extra_font("LatoLatin-Bold.ttf");
    recompui::register_extra_font("LatoLatin-BoldItalic.ttf");
    recompinput::players::set_player_count_range(1, 4);
    recompinput::players::set_single_player_mode(false);
    configure_frontend_input_defaults();
    recompui::update_game_mod_id(lambo::mods::game_id);
    create_frontend_settings(create_frontend_mods_tab);
    const bool new_profiles = !std::filesystem::exists(lambo::config::app_config_dir() / "controls-framework.json");
    recompui::config::finalize();
    apply_prompt_icon_style();
    refresh_prompt_descriptions();
    if (new_profiles) import_frontend_profiles();
    // Existing keyboard controls become a real, editable P1 profile. Do not
    // reset it on later launches. Other keyboard players have separate profiles.
    using namespace recompinput;
    const int keyboard = profiles::get_or_create_mp_keyboard_profile_index(0);
    if (new_profiles) {
        // Only seed an empty profile, including upgrades from the preview format.
        bool empty = true;
        for (int i = 0; i < int(GameInput::COUNT); ++i)
            for (size_t binding = 0; binding < num_bindings_per_input; ++binding)
                empty &= profiles::get_input_binding(keyboard, GameInput(i), binding).is_empty();
        if (empty) {
            const std::pair<GameInput, SDL_Scancode> keys[] = {
                {GameInput::A, SDL_SCANCODE_X}, {GameInput::B, SDL_SCANCODE_C},
                {GameInput::Z, SDL_SCANCODE_Z}, {GameInput::START, SDL_SCANCODE_RETURN},
                {GameInput::L, SDL_SCANCODE_Q}, {GameInput::R, SDL_SCANCODE_E},
                {GameInput::C_UP, SDL_SCANCODE_I}, {GameInput::C_DOWN, SDL_SCANCODE_K},
                {GameInput::C_LEFT, SDL_SCANCODE_J}, {GameInput::C_RIGHT, SDL_SCANCODE_L},
                {GameInput::X_AXIS_NEG, SDL_SCANCODE_LEFT}, {GameInput::X_AXIS_POS, SDL_SCANCODE_RIGHT},
                {GameInput::Y_AXIS_POS, SDL_SCANCODE_UP}, {GameInput::Y_AXIS_NEG, SDL_SCANCODE_DOWN}};
            for (auto [input, key] : keys) profiles::set_input_binding(keyboard, input, 0, InputField::keyboard(key));
            profiles::set_input_binding(keyboard, GameInput::X_AXIS_NEG, 1, InputField::keyboard(SDL_SCANCODE_A));
            profiles::set_input_binding(keyboard, GameInput::X_AXIS_POS, 1, InputField::keyboard(SDL_SCANCODE_D));
            profiles::set_input_binding(keyboard, GameInput::Y_AXIS_POS, 1, InputField::keyboard(SDL_SCANCODE_W));
            profiles::set_input_binding(keyboard, GameInput::Y_AXIS_NEG, 1, InputField::keyboard(SDL_SCANCODE_S));
            profiles::save_controls_config(lambo::config::app_config_dir() / "controls-framework.json");
        }
    }
    ensure_keyboard_menu_bindings();
    ensure_handbrake_binding();
    // Paddock-split launcher: a brand rail beside numbered
    // menu rows. Player assignment stays reachable through the Controls row,
    // matching the upstream game-options menu, which opens the controls tab
    // rather than starting assignment directly.
    recompui::register_launcher_init_callback([](recompui::LauncherMenu* menu) {
        LauncherActions actions;
        actions.request_play = [] { return startup && !wdc_setup_busy() && startup->request_play(); };
        actions.hide_launcher = [] { recompui::hide_all_contexts(); };
        actions.open_quick_race = [] { open_quick_race(QuickRaceFrom::Launcher); };
        actions.open_championship = [] { open_championship(QuickRaceFrom::Launcher); };
        actions.open_paint_shop = [] { open_paint_shop(QuickRaceFrom::Launcher); };
        actions.open_ghosts = [] { open_ghosts(QuickRaceFrom::Launcher); };
        actions.open_settings = [](LauncherSettingsPage page) {
            recompui::config::open();
            switch (page) {
            case LauncherSettingsPage::Current: break;
            case LauncherSettingsPage::Mods:
                recompui::config::set_tab("mods");
                break;
            case LauncherSettingsPage::Controls:
                recompui::config::set_tab(recompui::config::controls::id);
                break;
            }
        };
        actions.request_quit = [] {
            // The SDL pump in main.cpp turns SDL_QUIT into request_exit()
            // plus the deterministic exit sequence, exactly like closing
            // the window.
            SDL_Event quit{};
            quit.type = SDL_QUIT;
            SDL_PushEvent(&quit);
        };
        build_paddock_launcher(menu, actions);
    });
    RT64::SetRenderHooks(initialize, render, deinitialize);
}

bool handle_event(const SDL_Event& event) {
    // SDL owns dropped text; the shared installer owns file-drop payloads.
    if (event.type == SDL_DROPTEXT) { SDL_free(event.drop.file); return true; }
    SDL_Event copy = event;
    translate_keyboard_menu_event(copy);
    // RecompFrontend opens config while draining queued events in draw_hook.
    // Ask its own resolver before queueing so remapped menu presses refresh
    // the opening frame without charging ordinary gameplay buttons. Keyboard
    // events reach it after the port's binding translation above.
    if (!(copy.type == SDL_KEYDOWN && copy.key.repeat) && recompui::is_config_open_event(copy))
        settings_refresh_requested.store(true, std::memory_order_release);
    if (copy.type == SDL_CONTROLLERDEVICEADDED || copy.type == SDL_CONTROLLERDEVICEREMOVED)
        handle_controller_device_event(copy);
    else
        recompinput::handle_event(copy);
    return captures_input();
}
void open_launcher() { request(Page::Home); }
void open_settings() { request(Page::Settings); }
void open_controls() { request(Page::Controls); }
void open_graphics() { request(Page::Graphics); }
void open_enhancements() { request(Page::Enhancements); }
void open_haptics() { request(Page::Haptics); }
void open_mods() { request(Page::Mods); }
void open_achievements() { request(Page::Achievements); }
void report_mod_load_error(const char* message) {
    std::lock_guard lock(mod_error_mutex);
    mod_error = message;
}
void close_top_page() { overlay.request_close(); }
void toggle_settings() { if (captures_input()) close_top_page(); else open_settings(); }
bool is_initialized() { return ready.load(std::memory_order_acquire); }
bool overlay_visible_intent() { return captures_input(); }
bool captures_input() { return overlay.captures_input(); }
void shutdown() { RT64::SetRenderHooks(nullptr, nullptr, nullptr); if (ready.load()) deinitialize(); }
void save_frontend_preferences() {
    std::lock_guard lock(frontend_mutex());
    recompui::config::get_general_config().save_config();
    recompinput::profiles::save_controls_config(lambo::config::app_config_dir() / "controls-framework.json");
    lambo::config::flush_pending_graphics_updates();
}
}

#if defined(__ANDROID__)
#include <jni.h>

// Polled by the Android Activity (NativeMenu.java) so the on-screen pad steps
// aside while a frontend menu owns input and the menu receives every touch.
// It reads the same published capture state as the guest input gate, from an
// atomic, so it takes no frontend lock and never enters UI state.
extern "C" JNIEXPORT jboolean JNICALL
Java_io_github_alondero_lamborghinirecomp_NativeMenu_nativeIsOpen(JNIEnv*, jclass) {
    return lambo::ui::captures_input() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_io_github_alondero_lamborghinirecomp_NativeSteering_nativeSet(JNIEnv*, jclass, jfloat amount) {
    lambo::touch::steering.store(amount, std::memory_order_release);
}
#endif
