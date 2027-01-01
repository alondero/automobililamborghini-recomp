"""The calls from guest source to the port: one declaration, one address, one retail answer."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
GUEST = ROOT / "guest"
HEADERS = ("host_settings.h", "host_presentation.h", "host_lifecycle.h")
# Addresses of calls that are gone. A new call must not take one.
RETIRED = {"0x8F00002C": "lambo_scene_visibility_begin", "0x8F00005C": "lambo_flow_fov"}
FLAGS = ["-target", "mips", "-mcpu=mips2", "-mabi=32", "-O2", "-G0", "-mno-abicalls", "-mno-odd-spreg",
         "-mno-check-zero-division", "-fno-pic", "-ffreestanding", "-fno-builtin", "-fno-strict-aliasing",
         "-ffp-contract=off", "-fno-jump-tables", "-fomit-frame-pointer", "-Wall", "-Wextra", "-Werror"]


def code(path):
    return re.sub(r"/\*.*?\*/|//[^\n]*", "", path.read_text(encoding="utf-8"), flags=re.DOTALL)


def seams():
    """Every declared seam, with the header that has it."""
    found = {}
    for header in HEADERS:
        for name in re.findall(r"^HOST_(?:ANSWER|EVENT)\([^(]*?\b(lambo_\w+)\(", code(GUEST / header), re.MULTILINE):
            assert name not in found, name
            found[name] = header
    return found


def tick_answers():
    """What native_ticks.h answers with a constant in a retail build."""
    retail = code(GUEST / "native_ticks.h").split("#ifdef LAMBO_GUEST_VANILLA")[1].split("#else")[0]
    return set(re.findall(r"^(?:#define|static inline \w+) (\w+)", retail, re.MULTILINE))


def mips_clang():
    clang = shutil.which("clang")
    if not clang:
        return None
    targets = subprocess.run([clang, "--print-targets"], capture_output=True, text=True).stdout
    return clang if re.search(r"^\s*mips\s", targets, re.MULTILINE) else None


class SeamTests(unittest.TestCase):
    def test_every_call_is_declared_in_a_seam_header_only(self):
        called = set()
        for path in sorted(GUEST.glob("*.[ch]")):
            if path.name in HEADERS:
                continue
            text = code(path)
            self.assertFalse(re.findall(r"^(?:extern )?\w+ lambo_\w+\([^;{]*\);", text, re.MULTILINE), path.name)
            called |= set(re.findall(r"\b(lambo_\w+)\(", text))
        self.assertEqual(called, set(seams()))

    def test_every_seam_has_one_address_and_one_adapter(self):
        symbols = dict(re.findall(r"^(lambo_\w+) = (0x8F[0-9A-F]{6});",
                                  (GUEST / "symbols.ld").read_text(encoding="utf-8"), re.MULTILINE))
        self.assertEqual(set(symbols), set(seams()))
        self.assertEqual(len(set(symbols.values())), len(symbols))
        self.assertEqual(set(symbols.values()) & set(RETIRED), set())
        self.assertEqual(set(symbols) & set(RETIRED.values()), set())
        patches = (ROOT / "src/lambo_guest_patches.cpp").read_text(encoding="utf-8")
        calls = (ROOT / "src/lambo_guest_calls.h").read_text(encoding="utf-8")
        for name, address in symbols.items():
            self.assertIn(f"{{{address.lower()}, {name}}}", patches)
            self.assertIn(f"void {name}(uint8_t*, recomp_context*);", calls)

    def test_every_seam_is_documented(self):
        text = (ROOT / "docs/guest-host-seams.md").read_text(encoding="utf-8")
        self.assertEqual([name for name in seams() if f"`{name}`" not in text], [])


@unittest.skipUnless(mips_clang(), "Clang with MIPS support is not installed")
class VanillaBuildTests(unittest.TestCase):
    def test_vanilla_objects_do_not_refer_to_the_host(self):
        clang = mips_clang()
        sources = sorted(GUEST.glob("*.c"))
        ticks = tick_answers()
        self.assertIn("is_last_tick", ticks)
        with tempfile.TemporaryDirectory() as folder:
            def compile_one(job):
                source, vanilla = job
                output = Path(folder) / f"{source.stem}{'_vanilla' if vanilla else ''}.o"
                result = subprocess.run(
                    [clang, *FLAGS, *(["-DLAMBO_GUEST_VANILLA"] if vanilla else []), "-c", source, "-o", output],
                    capture_output=True, text=True)
                return result.stderr if result.returncode else output.read_bytes()
            with ThreadPoolExecutor(4) as pool:
                port = list(pool.map(compile_one, [(source, False) for source in sources]))
                vanilla = list(pool.map(compile_one, [(source, True) for source in sources]))
        for source, first, second in zip(sources, port, vanilla):
            with self.subTest(source.name):
                self.assertIsInstance(first, bytes, first)
                self.assertIsInstance(second, bytes, second)
                # Symbol names are plain text in the object's string table.
                self.assertNotIn(b"\0lambo_", second)
                text = code(source)
                if "LAMBO_GUEST_VANILLA" not in text and not ticks & set(re.findall(r"\w+", text)) \
                        and not re.search(r"\b(lambo|native_options)_\w+\(", text):
                    self.assertEqual(first, second, "the configurations differ without a host call")


if __name__ == "__main__":
    unittest.main()
