"""The Miyoo display-list interpreter gives each draw its own alpha threshold."""
import unittest

from tests.miyoo_renderer_build import CC, build_and_run


class MiyooAlphaStateTests(unittest.TestCase):
    @unittest.skipUnless(CC, "a host C compiler is required")
    def test_display_list_commands_set_the_threshold(self):
        build_and_run(self, "tests/test_miyoo_alpha_state.c", "tests/miyoo_gfx_stubs.c", "miyoo/hh/gfx/gfx_cc.c")


if __name__ == "__main__":
    unittest.main()
