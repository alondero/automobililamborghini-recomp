"""The settings header must keep Quit and Close inside the modal.

Background: the config modal's header is a flex row. Its left side holds the tab
labels and its right side the Quit and Close buttons. RecompFrontend gives the left side
no way to shrink, so once the labels are wider than the modal the buttons are laid
out past its edge and cannot be clicked. Patch 0032 lets the tab side take only the
width the right side leaves and wrap its labels onto further rows.

The layout needs a live RmlUi context, so the compiled fixture extracts the
patched header setup and records the layout calls against stub elements. The
right side never shrinks and the tab side shrinks, fills the remaining width and
wraps. RT64 captures with eight and twelve tabs are recorded in
docs/recompfrontend.md.
"""
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PATCH_NAME = "0032-recompfrontend-settings-header-wrap.patch"
PATCH = ROOT / "patches" / PATCH_NAME
MODAL = "recompui/src/elements/ui_modal.cpp"

FIXTURE = r"""
#include <cassert>
#include <cmath>
#include <string>
#include <vector>

namespace recompui {
enum class Unit { Percent, Pixels };
enum class FlexWrap { NoWrap, Wrap };

struct LayoutCall {
    int target; // 0 = left, 1 = right, 2 = tabs
    const char* name;
    float a, b, c;
};
static std::vector<LayoutCall> calls;
struct Element {
    float width = 0;
    Unit unit = Unit::Pixels;
    FlexWrap wrap = FlexWrap::NoWrap;
    int role = 1;
    Element* left = nullptr;
    Element* right = nullptr;
    Element() = default;
    explicit Element(Element*) {}
    Element* get_left() { return left; }
    Element* get_right() { return right; }
    void set_flex(float grow, float shrink, float basis) {
        calls.push_back({role, "flex", grow, shrink, basis});
    }
    void set_min_width(float value) {
        calls.push_back({role, "min_width", value, 0, 0});
    }
    void set_flex_shrink(float value) {
        calls.push_back({role, "shrink", value, 0, 0});
    }
    void set_width(float value, Unit u) {
        width = value; unit = u;
        calls.push_back({role, "width", value, float(u), 0});
    }
    void set_flex_wrap(FlexWrap value) {
        wrap = value;
        calls.push_back({role, "wrap", float(value), 0, 0});
    }
};
using TabSet = Element;
struct Context {
    template <typename T, typename... Args>
    T* create_element(Args... args) {
        T* element = new T(args...);
        element->role = 2;
        return element;
    }
};
void apply_header(Element* header, Context& context, TabSet*& tabs) {
    // INJECTED_HEADER
}
} // namespace recompui

int main() {
    using namespace recompui;
    Element left, right;
    left.role = 0;
    right.role = 1;
    Element header;
    header.left = &left;
    header.right = &right;
    Context context;
    TabSet* tabs = nullptr;
    apply_header(&header, context, tabs);
    assert(tabs != nullptr);
    auto find = [&](int target, const char* name) -> const LayoutCall* {
        for (const auto& call : calls)
            if (call.target == target && std::string(call.name) == name) return &call;
        return nullptr;
    };
    const auto* shrink = find(1, "shrink");
    assert(shrink != nullptr && shrink->a == 0.0f);
    const auto* flex = find(0, "flex");
    assert(flex != nullptr && flex->a == 1.0f && flex->b == 1.0f && flex->c == 0.0f);
    const auto* min_width = find(0, "min_width");
    assert(min_width != nullptr && min_width->a == 0.0f);
    const auto* width = find(2, "width");
    assert(width != nullptr && width->a == 100.0f && width->b == float(Unit::Percent));
    const auto* wrap = find(2, "wrap");
    assert(wrap != nullptr && wrap->a == float(FlexWrap::Wrap));
    return 0;
}
"""


def added_lines(patch_text, path):
    body = patch_text.split(f"+++ b/{path}\n", 1)[1]
    body = re.split(r"^diff --git ", body, maxsplit=1, flags=re.MULTILINE)[0]
    return [line[1:] for line in body.splitlines() if line.startswith("+")]


class SettingsHeaderLayoutTests(unittest.TestCase):
    def setUp(self):
        self.assertTrue(PATCH.is_file(), f"missing {PATCH.name}")
        self.added = added_lines(PATCH.read_text(encoding="utf-8"), MODAL)

    @unittest.skipUnless(shutil.which("g++"), "g++ needed for header fixture")
    def test_header_keeps_right_side_and_wraps_tabs(self):
        lines = [
            line for line in self.added
            if line.strip() and not line.lstrip().startswith("//")
        ]
        fixture = FIXTURE.replace("// INJECTED_HEADER", "\n    ".join(lines))
        with tempfile.TemporaryDirectory(prefix="lambo-header-") as temporary:
            tree = Path(temporary)
            cpp = tree / "header.cpp"
            exe = tree / "header.exe"
            cpp.write_text(fixture, encoding="utf-8")
            build = subprocess.run(
                ["g++", "-std=c++17", "-Wall", "-Wextra", str(cpp), "-o", str(exe)],
                capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            result = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)


if __name__ == "__main__":
    unittest.main()
