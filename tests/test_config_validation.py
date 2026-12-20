import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def added_lines(patch_name):
    # CI reads the pinned dependencies before applying their working-tree patch
    # series, so inspect the reviewed patch input rather than the local checkout.
    patch = (ROOT / "patches" / patch_name).read_text(encoding="utf-8")
    return "".join(
        line[1:] for line in patch.splitlines(keepends=True)
        if (line.startswith("+") and not line.startswith("+++")) or line.startswith(" ")
    )


class ConfigValidationTests(unittest.TestCase):
    def test_validation_and_pre_save_gate_commits(self):
        source = added_lines("0072-runtime-config-validation.patch")
        validation = source.index("save_rejection_option = validation_failure_option()")
        pre_save = source.index("save_rejection_option = pre_save_callback()")
        commit = source.index("apply_option_value(option)")
        self.assertLess(validation, pre_save)
        self.assertLess(pre_save, commit)

    def test_invalid_edits_disable_apply(self):
        source = added_lines("0073-recompfrontend-config-validation.patch")
        self.assertIn("return config->is_dirty() && config->can_save();", source)
        self.assertIn("can_apply_now = can_apply();", source)
        self.assertIn("element->focus_input();", source)

    def test_rejected_save_keeps_settings_open(self):
        source = added_lines("0073-recompfrontend-config-validation.patch")
        self.assertRegex(
            source,
            re.compile(
                r"if \(config::get_config\(id\)\.save_config\(\) &&\s*"
                r"close_context == TabCloseContext::ModalClose\)"
            ),
        )


if __name__ == "__main__":
    unittest.main()
