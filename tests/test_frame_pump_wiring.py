#!/usr/bin/env python3
"""Ties main.cpp's frame pump to the lock scopes in src/lambo_frame_pump.h (issue #401).

tests/test_frame_pump.cpp proves which phases run under the frontend mutex. This
checks that the blocking calls live in the phases that run without it, so moving
SDL_PollEvent or the audio pump back into update_frontend() fails here.
"""

import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

try:  # unittest discovery imports this as tests.test_frame_pump_wiring
    from tests.test_quit_path import function_body, require
    from tests.source_text import strip_non_code
except ImportError:  # ctest runs it as a script from tests/
    from test_quit_path import function_body, require
    from source_text import strip_non_code


class FramePumpWiringTests(unittest.TestCase):
    def test_blocking_work_stays_outside_the_frontend_mutex(self):
        check_wiring()


def check_wiring() -> None:
    source = (ROOT / "src" / "main.cpp").read_text(encoding="utf-8")

    stub = function_body(source, "static void update_gfx_stub(void*")
    require("lambo::frame_pump::run(lambo::ui::frontend_mutex()" in stub,
            "update_gfx_stub must run the pump through lambo::frame_pump::run")
    require("lock_guard" not in stub and "unique_lock" not in stub and
            "scoped_lock" not in stub,
            "update_gfx_stub must not take the frontend mutex itself")

    unlocked = {
        "void pump_audio()": "lambo::audio::pump()",
        "void collect_events()": "SDL_PollEvent(",
        "void show_advisory()": "SDL_ShowSimpleMessageBox(",
    }
    # The first-run ROM picker also uses simple error boxes, but it completes
    # before the frame pump and frontend mutex exist. Keep the uniqueness rule
    # scoped to source that can run once pumping starts.
    code = strip_non_code(source)
    startup_picker = function_body(code, "static StartupRomResult pick_startup_rom")
    # A lost graphics device is reported by the thread that noticed it. That thread
    # may hold the frontend mutex, so the pump could wait for it forever. The box
    # opens after this thread claimed the exit and saved, and the process ends next.
    final_exit = function_body(code, "static void harness_summary_and_exit(")
    steps = [final_exit.index(step) for step in (
        "claim_immediate_exit();", "lambo_pak_storage_flush();", "SDL_ShowSimpleMessageBox(", "std::_Exit(")]
    require(steps == sorted(steps) and "frontend_mutex" not in final_exit,
            "the last message box must come after the exit is claimed and saves are written")
    pump_time_source = code.replace(startup_picker, "").replace(final_exit, "")
    for signature, call in unlocked.items():
        require(call in function_body(source, signature),
                f"{call} must run in {signature}, outside the frontend mutex")
        require(pump_time_source.count(call) == 1,
                f"{call} must appear only in {signature} once the frame pump starts")


if __name__ == "__main__":
    unittest.main()
