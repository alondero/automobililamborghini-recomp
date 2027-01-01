"""Every PromptFont glyph the prompt resolver can return exists in the shipped font."""
import re
import unittest
from pathlib import Path

from PIL import ImageFont

ROOT = Path(__file__).resolve().parents[1]
HEADER = ROOT / "lib/RecompFrontend/recompinput/include/recompinput/promptfont.h"
SOURCES = (
    ROOT / "lib/RecompFrontend/recompinput/src/prompt.cpp",
    ROOT / "src/ui/lambo_prompts.cpp",
)
FONT = ROOT / "assets/frontend/promptfont/promptfont.ttf"


def promptfont_names():
    text = HEADER.read_text(encoding="utf-8")
    return {
        name: int(value, 16)
        for name, value in re.findall(r"^#define (PF_[A-Z0-9_]+)_INT 0x([0-9A-Fa-f]+)$", text, re.M)
    }


class PromptGlyphTests(unittest.TestCase):
    def test_every_used_glyph_is_defined_and_present_in_promptfont(self):
        names = promptfont_names()
        used = set()
        for source in SOURCES:
            used.update(re.findall(r"\bPF_[A-Z0-9_]+\b", source.read_text(encoding="utf-8")))
        missing_definitions = sorted(name for name in used if name not in names)
        self.assertEqual(missing_definitions, [], "prompt source uses undefined PromptFont names")
        font = ImageFont.truetype(str(FONT), 32)
        missing_glyph = (font.getmask("\U0010FFFF").size, bytes(font.getmask("\U0010FFFF")))
        missing_in_font = []
        for name in sorted(used):
            mask = font.getmask(chr(names[name]))
            if (mask.size, bytes(mask)) == missing_glyph:
                missing_in_font.append(f"{name} (U+{names[name]:04X})")
        self.assertEqual(missing_in_font, [], "PromptFont has no glyph for these used characters")


if __name__ == "__main__":
    unittest.main()
