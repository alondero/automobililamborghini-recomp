"""Shoulder tab actions must reach the header action buttons.

Patch 0032 wraps the settings tabs and keeps Reset, Quit and Close on the
header's right side. Directional navigation leaves the tab list for those
buttons, but the shoulder actions called TabbedModal::navigate_tab_direction,
which only walked the tabs and wrapped around them. A controller user could
never move the focus cursor onto Reset, Quit or Close with the shoulder buttons.

The compiled fixture replays the patched RecompFrontend source and extracts the
production modal/tab/element methods into minimal stubs, so the navigation order
is exercised without a window or renderer.
"""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from tests.extract_mod_menu_methods import CPP_NON_CODE
from tests.patched_source import patched_file

ROOT = Path(__file__).resolve().parents[1]
FRONTEND = ROOT / "lib" / "RecompFrontend"
MODAL = "recompui/src/elements/ui_modal.cpp"
TAB_SET = "recompui/src/elements/ui_tab_set.cpp"
ELEMENT = "recompui/src/elements/ui_element.cpp"


def extract_signature(source, signature):
    code = CPP_NON_CODE.sub(lambda match: " " * len(match.group()), source)
    start = code.index(signature)
    opening = code.index("{", start)
    depth = 0
    for end in range(opening, len(code)):
        depth += (code[end] == "{") - (code[end] == "}")
        if depth == 0:
            return source[start:end + 1]
    raise ValueError(f"unterminated function: {signature}")


FIXTURE = r"""
#include <cassert>
#include <functional>
#include <vector>

namespace recompui {
enum class CanFocus { No, Yes, NoAndNoChildren };
class Element;
static Element* focused_element = nullptr;

class Element {
public:
    std::vector<Element*> children;
    bool visible = true;
    bool focusable = true;
    bool container = false;
    virtual ~Element() = default;
    CanFocus is_focusable() {
        if (!visible) return CanFocus::NoAndNoChildren;
        if (container) return CanFocus::No;
        return focusable ? CanFocus::Yes : CanFocus::NoAndNoChildren;
    }
    void focus() { focused_element = this; }
    void get_focusable_children(std::vector<Element*> &out);
};

class Tab : public Element {
public:
    explicit Tab(int index) : tab_index(index) {}
    int tab_index;
    bool shown = true;
    bool get_visible() { return shown; }
    void set_selected(bool) {}
};

class TabSet : public Element {
public:
    std::vector<Tab*> tabs;
    int active_tab = -1;
    std::function<void(int)> change_tab_callback;
    int get_active_tab() const { return active_tab; }
    void set_active_tab(int tab_index, bool report_change) {
        if (tab_index >= static_cast<int>(tabs.size())) return;
        if (active_tab != tab_index) {
            active_tab = tab_index;
            if (report_change && change_tab_callback) change_tab_callback(active_tab);
        }
    }
    void focus_on_active_tab() {
        if (active_tab >= 0 && active_tab < static_cast<int>(tabs.size())) {
            tabs[active_tab]->focus();
        }
    }
    int get_next_tab_in_direction(int index, int direction);
    int get_tab_index(Element *element) const;
    int get_first_visible_tab() const;
    int get_last_visible_tab() const;
    int get_adjacent_tab_in_direction(int index, int direction) const;
};

struct Header : public Element {
    Element right;
    Header() { container = true; right.container = true; }
    Element* get_right() { return &right; }
};

struct TabContext {};

struct TabbedModal {
    std::vector<TabContext> tab_contexts;
    Header* header = nullptr;
    TabSet* tabs = nullptr;
    int current_tab_index = -1;
    void navigate_tab_direction(int direction);
    void set_selected_tab(int tab_index) { tabs->set_active_tab(tab_index, true); }
    void on_tab_change(int tab_index) {
        if (current_tab_index >= 0) {
            current_tab_index = tab_index;
        } else {
            current_tab_index = tab_index;
        }
    }
};

struct ContextId {
    Element* get_focused_element() const { return focused_element; }
};
ContextId get_current_context() { return {}; }

// INJECTED_METHODS
} // namespace recompui

using namespace recompui;

int main() {
    Element body;
    Header header;
    Element reset, quit, close;
    header.right.children = { &reset, &quit, &close };

    TabSet tab_set;
    Tab tabs[3] = { Tab(0), Tab(1), Tab(2) };
    for (auto &tab : tabs) {
        tab_set.tabs.push_back(&tab);
        header.children.push_back(&tab);
    }
    tab_set.active_tab = 2;

    TabbedModal modal;
    modal.header = &header;
    modal.tabs = &tab_set;
    modal.tab_contexts.resize(3);
    modal.current_tab_index = 2;
    tab_set.change_tab_callback = [&](int index) { modal.on_tab_change(index); };
    tabs[2].focus();

    // From the last tab, Right Shoulder reaches the header buttons in order.
    modal.navigate_tab_direction(1);
    assert(focused_element == &reset);
    modal.navigate_tab_direction(1);
    assert(focused_element == &quit);
    modal.navigate_tab_direction(1);
    assert(focused_element == &close);
    // Past the last button it wraps to the first tab and selects it.
    modal.navigate_tab_direction(1);
    assert(focused_element == &tabs[0]);
    assert(tab_set.active_tab == 0 && modal.current_tab_index == 0);

    // Left Shoulder walks back through the buttons before returning to tabs.
    modal.navigate_tab_direction(-1);
    assert(focused_element == &close);
    assert(tab_set.active_tab == 0);
    modal.navigate_tab_direction(-1);
    assert(focused_element == &quit);
    modal.navigate_tab_direction(-1);
    assert(focused_element == &reset);
    modal.navigate_tab_direction(-1);
    assert(focused_element == &tabs[2]);
    assert(tab_set.active_tab == 2 && modal.current_tab_index == 2);

    // A disabled action (Reset before play) is skipped.
    reset.focusable = false;
    modal.navigate_tab_direction(1);
    assert(focused_element == &quit);
    modal.navigate_tab_direction(1);
    assert(focused_element == &close);
    modal.navigate_tab_direction(1);
    assert(focused_element == &tabs[0]);
    modal.navigate_tab_direction(-1);
    assert(focused_element == &close);
    reset.focusable = true;

    // With focus in the page body, shoulders still switch tabs as before.
    focused_element = &body;
    tab_set.active_tab = 1;
    modal.current_tab_index = 1;
    modal.navigate_tab_direction(1);
    assert(focused_element == &tabs[2]);
    assert(tab_set.active_tab == 2 && modal.current_tab_index == 2);
    focused_element = &body;
    tab_set.active_tab = 1;
    modal.current_tab_index = 1;
    modal.navigate_tab_direction(-1);
    assert(focused_element == &tabs[0]);
    assert(tab_set.active_tab == 0 && modal.current_tab_index == 0);

    // Hidden tabs are skipped when walking or wrapping.
    focused_element = &body;
    tabs[1].shown = false;
    tab_set.active_tab = 0;
    modal.current_tab_index = 0;
    modal.navigate_tab_direction(1);
    assert(focused_element == &tabs[2]);
    return 0;
}
"""


@unittest.skipUnless((FRONTEND / ".git").exists(), "RecompFrontend submodule not initialized")
class SettingsHeaderShoulderNavTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tree = tempfile.TemporaryDirectory(prefix="lambo-shoulder-nav-")
        root = Path(cls.tree.name)
        modal = patched_file(FRONTEND, MODAL, root)
        tab_set = patched_file(FRONTEND, TAB_SET, root)
        element = patched_file(FRONTEND, ELEMENT, root)
        methods = [
            extract_signature(modal, "void TabbedModal::navigate_tab_direction(int direction)"),
            extract_signature(tab_set, "int TabSet::get_next_tab_in_direction(int index, int direction)"),
            extract_signature(tab_set, "int TabSet::get_tab_index(Element *element) const"),
            extract_signature(tab_set, "int TabSet::get_first_visible_tab() const"),
            extract_signature(tab_set, "int TabSet::get_last_visible_tab() const"),
            extract_signature(tab_set, "int TabSet::get_adjacent_tab_in_direction(int index, int direction) const"),
            extract_signature(element, "void Element::get_focusable_children(std::vector<Element *> &out)"),
        ]
        cls.source = FIXTURE.replace("// INJECTED_METHODS", "\n".join(methods))

    @classmethod
    def tearDownClass(cls):
        cls.tree.cleanup()

    @unittest.skipUnless(shutil.which("g++"), "g++ needed for shoulder navigation fixture")
    def test_shoulders_reach_header_actions(self):
        with tempfile.TemporaryDirectory(prefix="lambo-shoulder-nav-build-") as temporary:
            tree = Path(temporary)
            cpp = tree / "nav.cpp"
            exe = tree / "nav.exe"
            cpp.write_text(self.source, encoding="utf-8")
            build = subprocess.run(
                ["g++", "-std=c++17", "-Wall", "-Wextra", str(cpp), "-o", str(exe)],
                capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            result = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)


if __name__ == "__main__":
    unittest.main()
