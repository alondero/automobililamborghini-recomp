"""Check shipped frontend assets without starting a renderer."""
import re
import unittest
from pathlib import Path
from xml.etree import ElementTree

ROOT = Path(__file__).resolve().parents[1]
RECOMPUI = ROOT / "lib/RecompFrontend/recompui/src"


@unittest.skipUnless(RECOMPUI.is_dir(), "RecompFrontend submodule not initialized")
class FrontendAssetTests(unittest.TestCase):
    def test_shipped_assets(self):
        check_assets()


def check_assets() -> None:
    assets = ROOT / "assets/frontend"
    missing = set()
    for source in RECOMPUI.rglob("*.cpp"):
        for name in re.findall(r'"(icons/[^"\n]+\.svg)"', source.read_text(encoding="utf-8")):
            if not (assets / name).is_file():
                missing.add(name)
    assert not missing, f"Missing frontend icons: {sorted(missing)}"
    for icon in (assets / "icons").glob("*.svg"):
        ElementTree.parse(icon)
    for name in ("NotoEmoji-Regular.ttf", "NotoEmoji-LICENSE.txt", "promptfont/promptfont.ttf", "promptfont/LICENSE.txt", "Lato-LICENSE.txt", "recomp.rcss"):
        assert (assets / name).is_file(), f"Missing asset/license: {name}"
    assert "LatoLatin" in (assets / "recomp.rcss").read_text(encoding="utf-8")


if __name__ == "__main__":
    unittest.main()
