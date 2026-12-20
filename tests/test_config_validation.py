import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class ConfigValidationTests(unittest.TestCase):
    def test_validation_and_pre_save_gate_commits(self):
        source = (ROOT / "lib/N64ModernRuntime/librecomp/src/config.cpp").read_text(encoding="utf-8")
        validation = source.index("save_rejection_option = validation_failure_option()")
        pre_save = source.index("save_rejection_option = pre_save_callback()")
        commit = source.index("apply_option_value(option)")
        self.assertLess(validation, pre_save)
        self.assertLess(pre_save, commit)

    def test_invalid_edits_disable_apply(self):
        source = (ROOT / "lib/RecompFrontend/recompui/src/config/ui_config_page_options_menu.cpp").read_text(encoding="utf-8")
        self.assertIn("return config->is_dirty() && config->can_save();", source)
        self.assertIn("can_apply_now = can_apply();", source)
        self.assertIn("element->focus_input();", source)

    def test_rejected_save_keeps_settings_open(self):
        source = (ROOT / "lib/RecompFrontend/recompui/src/config/ui_config.cpp").read_text(encoding="utf-8")
        self.assertRegex(
            source,
            re.compile(
                r"if \(config::get_config\(id\)\.save_config\(\) &&\s*"
                r"close_context == TabCloseContext::ModalClose\)"
            ),
        )


if __name__ == "__main__":
    unittest.main()
