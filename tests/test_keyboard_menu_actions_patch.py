import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def patch_source():
    # CI reads pinned dependencies before applying their series, so inspect the
    # reviewed patch input rather than the local patched checkout.
    return (ROOT / "patches" / "0074-recompfrontend-keyboard-menu-actions.patch").read_text(encoding="utf-8")


class KeyboardMenuActionsPatchTests(unittest.TestCase):
    def test_keyboard_menu_rows_are_visible(self):
        source = patch_source()
        self.assertIn("wrapper->display_show();", source)
        self.assertIn("-            if (get_player_input_device() == recompinput::InputDevice::Keyboard) {", source)

    def test_multiplayer_keyboard_reset_preserves_menu_actions(self):
        source = patch_source()
        self.assertIn(
            "if (is_multiplayer_kb && !recompinput::get_game_input_is_menu(input)) {",
            source,
        )

    def test_keyboard_open_uses_translated_keycode(self):
        source = patch_source()
        self.assertIn("-        return event.key.keysym.scancode == SDL_SCANCODE_ESCAPE;", source)
        self.assertIn("+        return event.key.keysym.sym == SDLK_ESCAPE;", source)

    def test_sdl_backend_converts_canonical_tab_actions(self):
        source = (ROOT / "patches" / "0075-rmlui-sdl-f16-f17.patch").read_text(encoding="utf-8")
        self.assertIn("+\tcase SDLK_F16:          return Rml::Input::KI_F16;", source)
        self.assertIn("+\tcase SDLK_F17:          return Rml::Input::KI_F17;", source)


if __name__ == "__main__":
    unittest.main()
