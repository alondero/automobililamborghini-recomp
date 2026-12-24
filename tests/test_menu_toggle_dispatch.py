import unittest
from pathlib import Path

try:
    from tests.source_text import function_body
except ImportError:
    from source_text import function_body

ROOT = Path(__file__).resolve().parents[1]


def dispatch_source():
    text = (ROOT / "src" / "main.cpp").read_text(encoding="utf-8")
    return function_body(text, "static void dispatch_sdl_event(")


def route_source():
    text = (ROOT / "src" / "ui" / "lambo_frontend_input.cpp").read_text(encoding="utf-8")
    return function_body(text, "EventRoute route_event(")


class MenuToggleDispatchTests(unittest.TestCase):
    def test_controller_toggle_uses_binding_not_hardcoded_back(self):
        source = route_source()
        self.assertIn("controller_menu_toggle", source)
        self.assertIn("recompui::is_config_open_event(translated)", source)
        self.assertNotIn("SDL_CONTROLLER_BUTTON_BACK", source)

    def test_keyboard_opening_press_is_consumed(self):
        self.assertIn("if (keyboard_toggle", route_source())
        source = dispatch_source()
        keyboard = source.index("EventRoute::OpenSettings:")
        self.assertIn("lambo::ui::open_settings();", source[keyboard:keyboard + 500])
        self.assertIn("return;", source[keyboard:keyboard + 500])
        self.assertNotIn("settings_shortcut", source)

    def test_keyboard_binding_translation_precedes_toggle_matching(self):
        source = route_source()
        translate = source.index("translate_keyboard_menu_event(translated)")
        match = source.index("keyboard_toggle")
        self.assertLess(translate, match)

    def test_menu_toggle_close_cancels_binding_scan(self):
        source = dispatch_source()
        toggle = source.index("EventRoute::ToggleSettings:")
        self.assertIn("recompinput::binding::stop_scanning();", source[toggle:toggle + 700])

    def test_every_event_is_routed_before_the_frontend_sees_it(self):
        # lambo_frontend_settings covers what route_event decides. This covers that
        # the game asks it, once, before anything else can take a Select press.
        source = dispatch_source()
        self.assertEqual(1, source.count("lambo::ui::route_event(event, started"))
        self.assertLess(source.index("lambo::ui::route_event("), source.index("lambo::ui::handle_event(event)"))
        self.assertNotIn("is_config_open_event", source)


if __name__ == "__main__":
    unittest.main()
