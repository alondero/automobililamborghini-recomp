"""Run every host check that gates a pull request. CI runs this same command.

    python -m pip install -r tools/requirements.txt
    python tools/verify.py

It needs no ROM, generated code or native build. Skipped tests are listed; CI
passes --ci, which also fails when a test skips for any reason other than a ROM
or the Android NDK, the two things the public runners do not have.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
CI_SKIPS = r"\bROM\b|\.z64|cartridges?\b|\bNDK\b"


def checks(args):
    branch = ["tools/check_branch.py", "--head", args.head]
    branch += ["--event-file", args.event_file] if args.event_file else ["--base", args.base, "--worktree"]
    return {
        "whitespace": branch,
        "docs": ["tools/check_docs.py"],
        "lint": ["-m", "ruff", "check", "scripts", "tests", "tools"],
        "tests": ["tools/run_host_tests.py", *(["--allow-skip", CI_SKIPS] if args.ci else [])],
    }


def run(command):
    started = time.monotonic()
    result = subprocess.run([sys.executable, *command], cwd=ROOT, stdin=subprocess.DEVNULL,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return result.returncode, result.stdout.decode("utf-8", errors="replace"), time.monotonic() - started


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--ci", action="store_true", help="Fail when a test skips for want of an installable tool")
    parser.add_argument("--base", default="origin/main", help="Compare whitespace with this ref")
    parser.add_argument("--event-file", help="Select the base from a GitHub event instead")
    parser.add_argument("--head", default="HEAD")
    args = parser.parse_args()
    commands = checks(args)
    failed = []
    with ThreadPoolExecutor(len(commands)) as pool:
        for (name, command), (status, output, seconds) in zip(
                commands.items(), pool.map(run, commands.values()), strict=True):
            print(f"=== {name}: {'FAILED' if status else 'passed'} ({seconds:.1f}s): "
                  f"python {' '.join(command)}\n{output}", flush=True)
            if status:
                failed.append(name)
    print(f"Host checks failed: {', '.join(failed)}" if failed else "Host checks passed")
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
