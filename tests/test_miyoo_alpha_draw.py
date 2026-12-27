"""The Miyoo rasteriser applies the alpha threshold to colour and to depth."""
import unittest

from tests.miyoo_renderer_build import CC, build_and_run


class MiyooAlphaDrawTests(unittest.TestCase):
    @unittest.skipUnless(CC, "a host C compiler is required")
    def test_the_threshold_decides_which_pixels_are_drawn(self):
        build_and_run(self, "tests/test_miyoo_alpha_draw.c", "miyoo/hh/gfx/gfx_cc.c")


if __name__ == "__main__":
    unittest.main()
