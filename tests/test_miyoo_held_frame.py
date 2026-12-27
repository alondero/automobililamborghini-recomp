"""The Miyoo renderer shows a waiting picture before the next frame replaces it."""
import unittest

from tests.miyoo_renderer_build import CC, build_and_run


class MiyooHeldFrameTests(unittest.TestCase):
    @unittest.skipUnless(CC, "a host C compiler is required")
    def test_a_new_frame_shows_the_waiting_picture_first(self):
        build_and_run(self, "tests/test_miyoo_held_frame.c", "tests/miyoo_gfx_stubs.c", "miyoo/hh/gfx/gfx_cc.c")


if __name__ == "__main__":
    unittest.main()
