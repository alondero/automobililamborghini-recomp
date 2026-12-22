"""Run the Python host tests, one process per module, and report what did not run.

A skipped test is not a passed test. By default skips are allowed but listed with
their reasons. --require, --require-all and --allow-skip turn them into failures.
"""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]


def test_ids(suite):
    for test in suite:
        if isinstance(test, unittest.TestSuite):
            yield from test_ids(test)
        else:
            yield test.id()


def run_suite(suite):
    """Run a suite in this process and return a JSON-serializable report."""
    discovered = list(test_ids(suite))
    result = unittest.TextTestRunner(verbosity=1).run(suite)
    return {"discovered": discovered, "passed": result.wasSuccessful(),
            "skipped": [[test.id(), reason] for test, reason in result.skipped]}


def problems(reports, *, require_all=False, required=(), allow_skip=None):
    """List why the combined reports are not acceptable."""
    discovered = [name for report in reports for name in report["discovered"]]
    found = [] if discovered else ["No tests discovered"]
    found += [f"Required host checks not discovered: {module}" for module in required
              if not any(name.startswith(module + ".") for name in discovered)]
    for report in reports:
        for name, reason in report["skipped"]:
            # The skip reason names what is missing, such as NumPy, lib/rt64 or a ROM.
            if require_all or any(name.startswith(module + ".") for module in required):
                found.append(f"Required host check skipped: {name}: {reason}")
            elif allow_skip is not None and not re.search(allow_skip, reason):
                found.append(f"Host check skipped for a reason --allow-skip does not cover: {name}: {reason}")
    return found


def run_module(module):
    """Run one module in its own process, so modules cannot affect each other."""
    started = time.monotonic()
    with tempfile.TemporaryDirectory() as temp:
        report_path = Path(temp) / "report.json"
        process = subprocess.run(
            [sys.executable, str(Path(__file__).resolve()), "--module", module, "--report", str(report_path)],
            cwd=ROOT, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        # A module that crashes the interpreter leaves no report and must still fail.
        report = (json.loads(report_path.read_text(encoding="utf-8")) if report_path.is_file()
                  else {"discovered": [], "passed": False, "skipped": []})
    report.update(module=module, seconds=time.monotonic() - started,
                  output=process.stdout.decode("utf-8", errors="replace"))
    report["passed"] = report["passed"] and process.returncode == 0
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--require-all", action="store_true", help="Fail on any skipped test")
    parser.add_argument("--require", action="append", default=[], metavar="MODULE",
                        help="Fail if a test in this module skips; may be repeated")
    parser.add_argument("--allow-skip", metavar="REGEX",
                        help="Fail on any skip whose reason does not match")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 1, help="Modules to run at once")
    parser.add_argument("--module", help=argparse.SUPPRESS)
    parser.add_argument("--report", type=Path, help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.module:
        sys.path.insert(0, str(ROOT))
        report = run_suite(unittest.defaultTestLoader.loadTestsFromName(args.module))
        args.report.write_text(json.dumps(report), encoding="utf-8")
        return 0

    started = time.monotonic()
    modules = [f"tests.{path.stem}" for path in sorted((ROOT / "tests").glob("test_*.py"))]
    reports = []
    with ThreadPoolExecutor(max(1, args.jobs)) as pool:
        for report in pool.map(run_module, modules):
            reports.append(report)
            print(f"{'ok' if report['passed'] else 'FAIL':4} {report['module']} "
                  f"({len(report['discovered'])} tests, {len(report['skipped'])} skipped, {report['seconds']:.1f}s)",
                  flush=True)
    failed = [report for report in reports if not report["passed"]]
    for report in failed:
        print(f"\n=== {report['module']} ===\n{report['output']}", flush=True)
    skips = Counter(reason for report in reports for _, reason in report["skipped"])
    if skips:
        print("\nNot run:")
        for reason, count in skips.most_common():
            print(f"  {count:3} {reason}")
    found = problems(reports, require_all=args.require_all, required=args.require, allow_skip=args.allow_skip)
    total = sum(len(report["discovered"]) for report in reports)
    print(f"\nRan {total - skips.total()} of {total} tests in {time.monotonic() - started:.1f}s; "
          f"{len(failed)} modules failed")
    for problem in found:
        print(problem, file=sys.stderr)
    return 1 if failed or found else 0


if __name__ == "__main__":
    raise SystemExit(main())
