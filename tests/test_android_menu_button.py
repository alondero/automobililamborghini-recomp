"""Regression: the Android on-screen Menu button must act as the menu toggle.

The native event loop (src/main.cpp) toggles the settings overlay for the
port shortcut (F1) before the event reaches the frontend. Bound Toggle Menu
keys take the binding-owned path: an opening press is consumed rather than
queued, so it cannot close the same frame. The on-screen Menu must therefore
send the always-available F1 shortcut, not a binding-dependent key.
"""
import re
import unittest
from pathlib import Path

try:  # unittest discovery imports this as tests.test_android_menu_button
    from tests.source_text import function_body
except ImportError:  # direct execution from tests/
    from source_text import function_body

ROOT = Path(__file__).resolve().parents[1]
TOUCH_OVERLAY = ROOT / "android/app/src/main/java/io/github/alondero/lamborghinirecomp/TouchOverlay.java"
MAIN_CPP = ROOT / "src/main.cpp"
ROUTE_CPP = ROOT / "src/ui/lambo_frontend_input.cpp"

# Android KeyEvent constants the touch overlay can send, mapped to the SDL
# keysym the native loop observes. Unknown keys fail the test explicitly.
ANDROID_TO_SDL = {
    "KEYCODE_F1": "SDLK_F1",
    "KEYCODE_ESCAPE": "SDLK_ESCAPE",
}


def read_menu_button_keycode():
    text = TOUCH_OVERLAY.read_text(encoding="utf-8")
    match = re.search(r"\bMENU_KEY\s*=\s*KeyEvent\.(KEYCODE_\w+)", text)
    assert match is not None, "MENU_KEY declaration not found in TouchOverlay"
    return match.group(1)


def read_toggle_keysyms():
    text = MAIN_CPP.read_text(encoding="utf-8")
    dispatch = function_body(text, "static void dispatch_sdl_event(")
    route = function_body(ROUTE_CPP.read_text(encoding="utf-8"), "EventRoute route_event(")
    match = re.search(r"\bconst\s+bool\s+menu_button\s*=(.*?);", route, re.DOTALL)
    assert match is not None, "menu_button predicate not found in route_event"
    assert re.search(r"\blambo::ui::toggle_settings\s*\(\s*\)", dispatch), \
        "dispatch_sdl_event must toggle settings for the menu button"
    return set(re.findall(r"\bSDLK_\w+", match.group(1)))


class AndroidMenuButtonTests(unittest.TestCase):
    def test_menu_button_sends_toggle_key(self):
        keycode = read_menu_button_keycode()
        self.assertIn(keycode, ANDROID_TO_SDL, f"unmapped Android key: {keycode}")
        self.assertIn(
            ANDROID_TO_SDL[keycode],
            read_toggle_keysyms(),
            f"Menu sends {keycode}, which the native loop does not treat as the menu toggle",
        )


if __name__ == "__main__":
    unittest.main()
