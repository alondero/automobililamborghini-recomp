"""Every checked-in test file must be run by something.

A test that nothing builds or discovers looks like coverage and never fails.
"""
import re
import subprocess
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def tracked_tests():
    listed = subprocess.check_output(
        ["git", "ls-files", "--cached", "--others", "--exclude-standard"], cwd=ROOT, text=True)
    return [ROOT / name for name in listed.splitlines()
            if re.search(r"(^|/)test_[^/]*\.(py|c|cpp)$", name) and (ROOT / name).is_file()]


def cmake_text():
    files = [ROOT / "CMakeLists.txt", *sorted((ROOT / "cmake").rglob("*.cmake"))]
    # A comment that names a file does not run it.
    return re.sub(r"#[^\n]*", "", "\n".join(path.read_text(encoding="utf-8") for path in files))


def unwired(files, cmake, python):
    """Return a repair instruction for each test file that nothing runs."""
    found = []
    for path in files:
        named_in_cmake = re.search(rf"\b{re.escape(path.stem)}\b", cmake)
        if path.suffix == ".py":
            if path.parent != ROOT / "tests":
                found.append(f"{path.relative_to(ROOT)}: move it to tests/, the only discovered directory")
            elif not re.search(r"^\s+(async )?def test_", path.read_text(encoding="utf-8"), re.MULTILINE) \
                    and not named_in_cmake:
                found.append(f"{path.relative_to(ROOT)}: has no unittest case and no CTest entry")
        elif not named_in_cmake and path.name not in python:
            found.append(f"{path.relative_to(ROOT)}: add a target and add_test() in CMakeLists.txt")
    return found


class SuiteWiringTests(unittest.TestCase):
    def test_every_test_file_is_run(self):
        python = "\n".join(path.read_text(encoding="utf-8") for path in (ROOT / "tests").glob("*.py"))
        self.assertEqual(unwired(tracked_tests(), cmake_text(), python), [])

    def test_unwired_files_are_reported(self):
        missing = [ROOT / "tests/test_absent.cpp", ROOT / "tools/test_absent.py"]
        self.assertEqual(len(unwired(missing, "add_test(NAME other COMMAND test_absent_other)", "")), 2)


if __name__ == "__main__":
    unittest.main()
