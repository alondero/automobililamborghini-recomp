#!/usr/bin/env python3

import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

try:  # unittest discovery imports this as tests.test_quit_path
    from tests.source_text import function_body, strip_non_code
except ImportError:  # ctest runs it as a script from tests/
    from source_text import function_body, strip_non_code


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


class QuitPathTests(unittest.TestCase):
    def test_window_close_uses_the_immediate_exit(self):
        check_quit_path()


def check_quit_path() -> None:
    source = (ROOT / "src" / "main.cpp").read_text(encoding="utf-8")
    exit_body = function_body(source, "static void application_exit_success()")

    # This function runs on librecomp's primary thread while RT64 can still invoke
    # draw hooks from its presentation thread. It must not touch RmlUi or RT64 before
    # process termination (issue #163).
    require("std::_Exit(0)" in exit_body,
            "the window-close path must terminate without falling into runtime teardown")
    require("lambo::ui::shutdown" not in exit_body,
            "the window-close path must not destroy UI state while RT64 may render it")

    # std::_Exit() runs no destructors, so a ghost or a picture that is still being
    # written would be lost.
    for function in ("application_exit_success()", "boot_summary_and_exit()", "harness_summary_and_exit("):
        body = strip_non_code(function_body(source, f"static void {function}"))
        require(body.index("finish_writing_files();") < body.index("std::_Exit("),
                f"{function} must wait for the files that are being written")
    writes = function_body(source, "static void finish_writing_files()")
    require("lambo::ghost::finish_saving();" in writes and "lambo::photo::finish();" in writes,
            "ghosts and pictures are written on threads of their own")

    pump = function_body(source, "void update_frontend()")
    require("dispatch_sdl_event(event)" in pump,
            "the frame pump must dispatch every collected SDL event")
    event_dispatch = function_body(source, "static void dispatch_sdl_event(")
    require("event.type == SDL_QUIT" in event_dispatch and
            "SDL_WINDOWEVENT_CLOSE" in event_dispatch and
            "application_exit_success();" in event_dispatch,
            "SDL quit and window-close events must use the immediate safe exit path")

    # Port-owned header/launcher callbacks must preserve patch 0017's shutdown
    # contract. Direct runtime quit bypasses the pump and tears down live threads.
    frontend = (ROOT / "src" / "ui" / "lambo_frontend.cpp").read_text(encoding="utf-8")
    require("ultramodern::quit(" not in strip_non_code(frontend),
            "frontend quit actions must post SDL_QUIT instead of tearing down the runtime")
    header = function_body(frontend, "void create_settings_header()")
    require("SDL_QUIT" in header and "SDL_PushEvent(" in header,
            "the pre-game settings Quit action must reach the SDL exit pump")


if __name__ == "__main__":
    unittest.main()
