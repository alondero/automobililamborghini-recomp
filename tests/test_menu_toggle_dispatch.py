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


class MenuToggleDispatchTests(unittest.TestCase):
    def test_controller_toggle_uses_binding_not_hardcoded_back(self):
        source = dispatch_source()
        self.assertIn("controller_menu_toggle", source)
        self.assertIn("recompui::is_config_open_event(translated)", source)
        self.assertNotIn("SDL_CONTROLLER_BUTTON_BACK", source)

    def test_keyboard_opening_press_is_consumed(self):
        source = dispatch_source()
        keyboard = source.index("if (keyboard_toggle")
        self.assertIn("lambo::ui::open_settings();", source[keyboard:keyboard + 500])
        self.assertIn("return;", source[keyboard:keyboard + 500])
        self.assertNotIn("settings_shortcut", source)

    def test_keyboard_binding_translation_precedes_toggle_matching(self):
        source = dispatch_source()
        translate = source.index("translate_keyboard_menu_event(translated)")
        match = source.index("keyboard_toggle")
        self.assertLess(translate, match)

    def test_menu_toggle_close_cancels_binding_scan(self):
        source = dispatch_source()
        toggle = source.index("if ((menu_button || controller_menu_toggle)")
        self.assertIn("recompinput::binding::stop_scanning();", source[toggle:toggle + 700])


if __name__ == "__main__":
    unittest.main()
