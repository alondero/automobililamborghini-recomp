"""The quit confirmation must dismiss on the controller's Back action.

Background: the quit confirmation is the shared recompui prompt, opened from the
config modal's quit button while the game is running. Upstream builds the prompt
from plain ``Element``s with ``events_enabled = 0``, so no element in that tree
attaches an RmlUi Keydown listener and ``recompui::menu_action_mapping`` never
turns a controller press into an ``EventType::MenuAction``. A is accepted because
``ACCEPT_MENU`` maps to Return, which RmlUi handles natively on the focused
button; the Back binding maps to the synthetic F15 key, which nothing consumes.
The result is a prompt no controller button can back out of (issue #250).

The affected code lives in the pinned RecompFrontend submodule, so the behavior
ships as patches/0019. The patch adds a self-contained PromptWindow element; the
compiled fixture below extracts that added class and drives process_event with
stub RmlUi types. The pressing device's own Back binding is covered executably by
tests/test_frontend_settings.cpp.
"""
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches" / "0019-recompfrontend-prompt-back-cancels.patch"
PROMPT = "recompui/src/composites/ui_prompt.cpp"

FIXTURE = r"""
#include <cassert>
#include <cstdio>
#include <functional>
#include <string>
#include <string_view>
#include <variant>

namespace recompui {
struct ResourceId {};
enum class EventType { Other, MenuAction };
enum class MenuAction { Confirm, Back };
struct EventMenuAction { MenuAction action; };
struct Event {
    EventType type;
    std::variant<EventMenuAction> variant;
};
int Events(EventType) { return 1; }
class Element {
public:
    int events;
    std::function<void()> cancel_callback;
    std::function<void()> confirm_callback;
    Element(ResourceId, Element*, int events, std::string_view, bool) : events(events) {}
    virtual ~Element() = default;
    virtual void process_event(const Event&) {}
    virtual std::string_view get_type_name() { return {}; }
    void run_cancel_callback() { if (cancel_callback) cancel_callback(); }
    void run_confirm_callback() { if (confirm_callback) confirm_callback(); }
};
// INJECTED_CLASS
} // namespace recompui

int main() {
    using namespace recompui;
    PromptWindow window(ResourceId{}, nullptr);
    Element& element = window;
    assert(window.events == int(EventType::MenuAction));
    assert(element.get_type_name() == "PromptWindow");
    int cancels = 0;
    bool confirms = false;
    window.cancel_callback = [&] { ++cancels; };
    window.confirm_callback = [&] { confirms = true; };
    element.process_event({EventType::MenuAction, EventMenuAction{MenuAction::Back}});
    assert(cancels == 1 && !confirms);
    element.process_event({EventType::MenuAction, EventMenuAction{MenuAction::Confirm}});
    assert(cancels == 1 && !confirms);
    element.process_event({EventType::Other, EventMenuAction{MenuAction::Back}});
    assert(cancels == 1 && !confirms);
    return 0;
}
"""


def touched_files(patch_text):
    return re.findall(r"^diff --git a/\S+ b/(\S+)$", patch_text, re.MULTILINE)


def added_lines(patch_text):
    body = patch_text.split(f"+++ b/{PROMPT}\n", 1)[1]
    return [line[1:] for line in body.splitlines()
            if line.startswith("+") and not line.startswith("+++")]


def prompt_window_class(lines):
    start = next(index for index, line in enumerate(lines)
                 if "class PromptWindow" in line)
    end = next(index for index in range(start + 1, len(lines))
               if lines[index].strip() == "};")
    return "\n".join(lines[start:end + 1])


class PromptBackActionTests(unittest.TestCase):
    def setUp(self):
        self.assertTrue(PATCH.is_file(), f"missing {PATCH.name}")
        self.patch = PATCH.read_text(encoding="utf-8")
        self.added = added_lines(self.patch)

    def test_patch_only_edits_the_prompt(self):
        self.assertEqual(touched_files(self.patch), [PROMPT])

    def test_back_is_not_bound_to_a_physical_button(self):
        # cont_button_to_key already resolves the pressing device's Back binding,
        # so naming a button here would override a player's remap.
        offenders = [
            line for line in self.added if "SDL_CONTROLLER_BUTTON" in line
        ]
        self.assertEqual(offenders, [], "the prompt hard-codes a controller button")

    def test_quit_stays_on_explicit_confirmation(self):
        # Back must never reach the affirmative action, and the quit prompt's own
        # quit callback must not become part of this change.
        self.assertFalse(
            any("run_confirm_callback()" in line for line in self.added),
            "the Back action was wired to the confirm path",
        )
        self.assertFalse(
            any("ultramodern::quit" in line for line in self.added),
            "the patch moved the quit action into the prompt element",
        )

    @unittest.skipUnless(shutil.which("g++"), "g++ needed for prompt fixture")
    def test_prompt_dispatches_back_to_cancel_only(self):
        fixture = FIXTURE.replace(
            "// INJECTED_CLASS", prompt_window_class(self.added))
        with tempfile.TemporaryDirectory(prefix="lambo-prompt-") as temporary:
            tree = Path(temporary)
            cpp = tree / "prompt.cpp"
            exe = tree / "prompt.exe"
            cpp.write_text(fixture, encoding="utf-8")
            build = subprocess.run(
                ["g++", "-std=c++17", "-Wall", "-Wextra", str(cpp), "-o", str(exe)],
                capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            result = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)


if __name__ == "__main__":
    unittest.main()
