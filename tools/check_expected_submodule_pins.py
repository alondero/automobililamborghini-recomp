"""Fail when a reviewed dependency pin moves without its independent expectation."""
import json
from pathlib import Path, PurePosixPath
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
EXPECTATIONS = ROOT / "tools/ci/expected_submodule_shas.json"
SHA = re.compile(r"[0-9a-f]{40}")


def validate_relative(path):
    relative = PurePosixPath(path)
    if relative.is_absolute() or ".." in relative.parts or not relative.parts:
        raise ValueError(f"invalid submodule path in expectations: {path}")
    return path


def load_expectations(path):
    data = json.loads(Path(path).read_text(encoding="utf-8"))
    entries = data.get("submodules")
    if not isinstance(entries, dict) or not entries:
        raise ValueError("expectations must contain a nonempty 'submodules' object")
    validated = {}
    for name, entry in entries.items():
        validate_relative(name)
        if not isinstance(entry, dict) or not SHA.fullmatch(str(entry.get("sha", ""))):
            raise ValueError(f"{name}: expected a lowercase 40-digit upstream SHA")
        validated[name] = entry
    return validated


def recorded_gitlink(root, relative):
    line = subprocess.check_output(
        ["git", "-C", str(root), "ls-tree", "HEAD", "--", relative],
        text=True,
    ).strip()
    if not line:
        raise ValueError(f"{relative}: no gitlink is recorded at HEAD")
    metadata, _, name = line.partition("\t")
    fields = metadata.split()
    if name != relative or len(fields) != 3 or fields[:2] != ["160000", "commit"]:
        raise ValueError(f"{relative}: HEAD entry is not a submodule gitlink")
    return fields[2]


def verify_expected_pins(root=ROOT, expectations_path=EXPECTATIONS):
    expectations = load_expectations(expectations_path)
    mismatches = []
    for relative, entry in sorted(expectations.items()):
        actual = recorded_gitlink(root, relative)
        expected = entry["sha"]
        if actual != expected:
            mismatches.append((relative, actual, expected, entry.get("upstream", "unknown upstream")))
    return mismatches


def main():
    try:
        mismatches = verify_expected_pins()
    except (OSError, ValueError, json.JSONDecodeError, subprocess.CalledProcessError) as error:
        print(f"dependency pin check failed: {error}", file=sys.stderr)
        return 1
    if mismatches:
        for relative, actual, expected, upstream in mismatches:
            print(f"{relative}: gitlink {actual} does not match expected upstream pin {expected} ({upstream})",
                  file=sys.stderr)
        print("Update tools/ci/expected_submodule_shas.json in the same reviewed change as an intentional pin bump.",
              file=sys.stderr)
        return 1
    print("dependency pins match the independently recorded upstream expectations")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
