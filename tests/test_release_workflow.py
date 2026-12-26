"""The release workflow's Linux job runs the Python host suite, so it installs its dependencies."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[1]
WORKFLOW = (ROOT / ".github/workflows/build-release.yml").read_text(encoding="utf-8")


def job(name):
    start = WORKFLOW.index(f"\n  {name}:\n")
    following = re.search(r"\n  [a-z][a-z0-9-]*:\n", WORKFLOW[start + 1:])
    end = start + 1 + following.start() if following else len(WORKFLOW)
    return WORKFLOW[start:end]


class LinuxReleaseJobTests(unittest.TestCase):
    def test_installs_python_imaging_and_numpy_for_host_tests(self):
        linux = job("build-linux")
        self.assertIn("python3-pil", linux)
        self.assertIn("python3-numpy", linux)


if __name__ == "__main__":
    unittest.main()
