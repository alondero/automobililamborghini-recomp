"""A green host run must not hide a skipped, missing or crashed regression."""
import contextlib
import io
import subprocess
import unittest
from unittest import mock

from tools import run_host_tests
from tools.run_host_tests import problems, run_suite


class RequiredChecksTests(unittest.TestCase):
    def report(self, reason="missing optional fixture"):
        class OptionalFixture(unittest.TestCase):
            @unittest.skip(reason)
            def test_check(self):
                pass
        with contextlib.redirect_stderr(io.StringIO()):
            return run_suite(unittest.TestSuite([OptionalFixture("test_check")]))

    def test_optional_skip_is_allowed(self):
        self.assertEqual(problems([self.report()]), [])

    def test_missing_required_module_fails(self):
        self.assertEqual(problems([self.report()], required=("other.module",)),
                         ["Required host checks not discovered: other.module"])

    def test_empty_suite_fails(self):
        self.assertEqual(problems([]), ["No tests discovered"])

    def test_strict_suite_skip_fails(self):
        self.assertEqual(len(problems([self.report()], require_all=True)), 1)

    def test_required_skip_report_names_the_check_and_reason(self):
        found, = problems([self.report("needs the Japanese dump")], required=(__name__,))
        self.assertIn("test_check", found)
        self.assertIn("needs the Japanese dump", found)

    def test_only_skips_with_an_allowed_reason_pass(self):
        self.assertEqual(problems([self.report("USA ROM not present")], allow_skip="ROM"), [])
        found, = problems([self.report("g++ needed for fixture")], allow_skip="ROM")
        self.assertIn("g++ needed for fixture", found)

    def test_module_that_dies_without_a_report_fails(self):
        dead = subprocess.CompletedProcess([], -11, stdout=b"Segmentation fault")
        with mock.patch.object(run_host_tests.subprocess, "run", return_value=dead):
            report = run_host_tests.run_module("tests.test_anything")
        self.assertFalse(report["passed"])
        self.assertIn("Segmentation fault", report["output"])


if __name__ == "__main__":
    unittest.main()
