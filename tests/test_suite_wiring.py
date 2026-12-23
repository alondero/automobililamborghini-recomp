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
    text = re.sub(r"#[^\n]*", "", "\n".join(path.read_text(encoding="utf-8") for path in files))
    return text.replace("\\\n", "")  # a quoted argument may continue on the next line


def commands(text):
    """Yield (name, argument text) for each CMake command, honouring nested parentheses."""
    position = 0
    while match := re.compile(r"\b(\w+)\s*\(").search(text, position):
        depth, end = 1, match.end()
        while depth and end < len(text):
            depth += {"(": 1, ")": -1}.get(text[end], 0)
            end += 1
        yield match[1], text[match.end():end - 1]
        position = end


def expand(text):
    """Replace calls to functions defined in the text with their bodies, and resolve set()."""
    functions = {}
    for match in re.finditer(r"\bfunction\s*\(([^)]*)\)(.*?)\bendfunction\s*\(\s*\)", text, re.DOTALL):
        name, *parameters = match[1].split()
        functions[name] = (parameters, match[2])
    text = re.sub(r"\bfunction\s*\(.*?\bendfunction\s*\(\s*\)", "", text, flags=re.DOTALL)

    def run(body, variables):
        for name, arguments in commands(body):
            arguments = re.sub(r"\$\{(\w+)\}", lambda m: variables.get(m[1], m[0]), arguments)
            if name == "set" and len(arguments.split()) > 1:
                key, value = arguments.split(None, 1)
                variables[key] = value
            elif name in functions:
                parameters, inner = functions[name]
                yield from run(inner, {**variables, **dict(zip(parameters, arguments.split()))})
            else:
                yield name, arguments
    return list(run(text, {}))


def files_run_by_ctest(cmake):
    """Name the files that an add_test() command runs, directly or by building its target."""
    contents, tests = {}, []
    for name, arguments in expand(cmake):
        if name in ("add_executable", "add_library", "target_sources", "target_link_libraries"):
            target, *rest = arguments.split() or [""]
            contents.setdefault(target, set()).update(re.findall(r"[\w.+-]+", " ".join(rest)))
        elif name == "add_test":
            tests.append(arguments.partition("COMMAND")[2])
    reached, pending = set(), set(re.findall(r"[\w.+-]+", " ".join(tests)))
    while pending:
        word = pending.pop()
        reached.add(word)
        pending |= contents.get(word, set()) - reached
    return reached


def unwired(files, cmake, python, workflows=""):
    """Return a repair instruction for each test file that nothing runs.

    `python` maps each test module's stem to its text. A C test may be compiled by
    the module of the same name, or by a workflow command.
    """
    by_ctest, found = files_run_by_ctest(cmake), []
    for path in files:
        if path.suffix == ".py":
            if path.parent != ROOT / "tests":
                found.append(f"{path.relative_to(ROOT)}: move it to tests/, the only discovered directory")
            elif not re.search(r"^\s+(async )?def test_", path.read_text(encoding="utf-8"), re.MULTILINE) \
                    and not {path.name, f"tests.{path.stem}"} & by_ctest:
                found.append(f"{path.relative_to(ROOT)}: has no unittest case and no CTest entry")
        elif path.name not in by_ctest and path.name not in python.get(path.stem, "") \
                and f"tests/{path.name}" not in workflows:
            found.append(f"{path.relative_to(ROOT)}: add a target and add_test() in CMakeLists.txt")
    return found


class SuiteWiringTests(unittest.TestCase):
    def test_every_test_file_is_run(self):
        python = {path.stem: path.read_text(encoding="utf-8") for path in (ROOT / "tests").glob("*.py")}
        workflows = "\n".join(re.sub(r"(?m)^\s*#.*$", "", path.read_text(encoding="utf-8"))
                              for path in (ROOT / ".github/workflows").glob("*.yml"))
        self.assertEqual(unwired(tracked_tests(), cmake_text(), python, workflows), [])

    def test_unwired_files_are_reported(self):
        missing = [ROOT / "tests/test_absent.cpp", ROOT / "tools/test_absent.py"]
        self.assertEqual(len(unwired(missing, "add_test(NAME other COMMAND test_absent_other)", {})), 2)

    def test_building_a_test_without_running_it_is_reported(self):
        source = [ROOT / "tests/test_absent.cpp"]
        built = "add_executable(absent_tests tests/test_absent.cpp)\n"
        self.assertEqual(len(unwired(source, built, {})), 1)
        self.assertEqual(len(unwired(source, built + "add_test(NAME absent_tests COMMAND other)", {})), 1)
        for run in ("absent_tests --all", "$<TARGET_FILE:absent_tests>"):
            self.assertEqual(unwired(source, built + f"add_test(NAME absent COMMAND {run})", {}), [])

    def test_functions_variables_and_libraries_are_followed(self):
        source = [ROOT / "tests/test_absent.cpp"]
        define = """function(add_case stem source)
            set(target case_${stem})
            add_executable(${target} ${source})
            RUN
        endfunction()
        """
        call = "add_case(absent tests/test_absent.cpp)"
        self.assertEqual(unwired(source, define.replace("RUN", "add_test(NAME a COMMAND ${target})") + call, {}), [])
        self.assertEqual(len(unwired(source, define.replace("RUN", "") + call, {})), 1)
        library = ("add_library(host OBJECT tests/test_absent.cpp)\nadd_executable(runner main.cpp)\n"
                   "target_link_libraries(runner PRIVATE host)\n")
        self.assertEqual(len(unwired(source, library, {})), 1)
        self.assertEqual(unwired(source, library + "add_test(NAME r COMMAND runner)", {}), [])


if __name__ == "__main__":
    unittest.main()
