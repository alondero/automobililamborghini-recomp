#!/usr/bin/env python3
"""Holds src/lambo_config.cpp to the graphics snapshot's thread contract (issue #265).

The settings Apply writes the GraphicsConfig snapshot on the render thread while
the main-thread pump reads it, so every access must hold g_graphics_snapshot_mutex.
tests/test_live_config.cpp exercises that across threads, but a torn read depends
on timing and that test can pass without the lock. This check follows braced scopes
(ignoring comments and literals) so it accepts equivalent formatting and extra
statements inside a guard's scope while rejecting unguarded or unbraced accesses.
"""

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

try:  # unittest discovery imports this as tests.test_graphics_snapshot_locking
    from tests.test_quit_path import require
    from tests.source_text import strip_non_code
except ImportError:  # ctest runs it as a script from tests/
    from test_quit_path import require
    from source_text import strip_non_code

SNAPSHOT = "g_current_graphics"
DEFINITION = re.compile(
    r"ultramodern::renderer::GraphicsConfig\s+" + SNAPSHOT + r"\s*\{\s*\}\s*;"
)
LOCK = re.compile(
    r"std::lock_guard\s*<\s*std::mutex\s*>\s+lock\s*\(\s*g_graphics_snapshot_mutex\s*\)\s*;"
)


def unlocked_accesses(source: str) -> list[int]:
    """Return line numbers of snapshot accesses outside a braced lock scope."""
    code = strip_non_code(source)
    token = re.compile(
        r"\{|\}|" + DEFINITION.pattern + r"|" + LOCK.pattern + r"|" + SNAPSHOT
    )
    # Each braced scope records whether a lock guard was seen directly in it.
    scopes: list[bool] = []
    unlocked = []
    previous_token_end = 0
    for match in token.finditer(code):
        text = match.group(0)
        if text == "{":
            scopes.append(False)
        elif text == "}":
            if scopes:
                scopes.pop()
        elif DEFINITION.fullmatch(text):
            pass
        elif LOCK.fullmatch(text):
            before = code[previous_token_end:match.start()].rstrip()
            braced_body = before.endswith(("{", ";", "}")) or not before
            unbraced_control = before.endswith(")")
            if scopes and braced_body and not unbraced_control:
                scopes[-1] = True
        elif text == SNAPSHOT:
            if not any(scopes):
                unlocked.append(code.count("\n", 0, match.start()) + 1)
        previous_token_end = match.end()
    return unlocked


class GraphicsSnapshotLockingTests(unittest.TestCase):
    def test_snapshot_is_only_used_under_its_lock(self):
        check_snapshot_locking()


def check_snapshot_locking() -> None:
    source = (ROOT / "src" / "lambo_config.cpp").read_text(encoding="utf-8")

    require(len(DEFINITION.findall(strip_non_code(source))) == 1,
            "lambo_config.cpp must define the graphics snapshot exactly once")
    require(LOCK.search(strip_non_code(source)) is not None,
            "the graphics snapshot lock is never taken")
    unlocked = unlocked_accesses(source)
    require(not unlocked,
            f"{SNAPSHOT} is used without g_graphics_snapshot_mutex at "
            f"src/lambo_config.cpp line(s) {unlocked}")

    read = f"return {SNAPSHOT}.ds_option;"
    lock = "std::lock_guard<std::mutex> lock(g_graphics_snapshot_mutex);"
    require(unlocked_accesses(f"int f() {{\n{lock}\n{read}\n}}") == [],
            "the checker rejected a read in the guard's scope")
    require(unlocked_accesses(
        f"int f() {{\n{lock}\nint extra = 1;\n{read}\n}}") == [],
            "the checker rejected a read after another statement in the guard's scope")
    require(unlocked_accesses(f"int f() {{\n{read}\n}}") == [2],
            "the checker accepted a read without a guard")
    require(unlocked_accesses(
        f"int f(bool take_lock) {{\nif (take_lock)\n{lock}\n{read}\n}}") == [4],
            "the checker accepted a read after a guard scoped to an unbraced if")
    require(unlocked_accesses(f"int f() {{\n{{\n{lock}\n}}\n{read}\n}}") == [5],
            "the checker accepted a read after the guard's block ended")
    require(unlocked_accesses(
        f"// {SNAPSHOT} access in a comment\nint f() {{\n/* {SNAPSHOT} */\n{read}\n}}") == [4],
            "the checker treated a comment as a snapshot access")


if __name__ == "__main__":
    unittest.main()
