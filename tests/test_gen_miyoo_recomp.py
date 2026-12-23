"""Miyoo Mini recompiler inputs: what the handheld build keeps, drops and replaces."""
import importlib.util
from pathlib import Path
import struct
import tomllib
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("gen_miyoo_recomp", ROOT / "scripts/gen_miyoo_recomp.py")
miyoo = importlib.util.module_from_spec(spec)
spec.loader.exec_module(miyoo)


class PlanTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.section, cls.patches = miyoo.load_inputs()
        cls.funcs, cls.hle, cls.stubs, cls.ignored, cls.trapped = miyoo.plan(cls.section, cls.patches)
        cls.names = {name for name, _, _ in cls.funcs}

    def test_every_libultra_route_is_renamed_and_ignored(self):
        self.assertIn("osRecvMesg", self.hle)
        self.assertIn("__osViInit", self.hle)
        for name, routed in self.hle.items():
            self.assertEqual(routed, "hle_" + name)
            self.assertIn(routed, self.ignored)

    def test_native_overrides_get_no_recompiled_body(self):
        for name in miyoo.NATIVE:
            self.assertIn(name, self.ignored)
            self.assertNotIn(name, self.trapped)

    def test_functions_with_a_guest_source_leave_their_rom_body_out(self):
        registry = tomllib.loads((ROOT / "decompilation.toml").read_text(encoding="utf-8"))
        self.assertEqual(miyoo.GUEST_BODIES, {entry["symbol"] for entry in registry["replacement"]})
        for name in miyoo.GUEST_BODIES:
            self.assertIn(name, self.names)
            self.assertIn(name, self.ignored)
            self.assertNotIn(name, self.trapped)
            self.assertNotIn(name, self.stubs)

    def test_no_function_is_both_stubbed_and_ignored(self):
        self.assertFalse(set(self.stubs) & set(self.ignored))

    def test_trapped_functions_have_no_runtime_replacement(self):
        replaced = set(miyoo.NATIVE) | set(self.hle.values())
        self.assertFalse(set(self.trapped) & replaced)


def elf(sections, relocation=None):
    """A small big-endian ELF32 file: {name: (address, bytes)} and one R_MIPS_32 (address, value)."""
    bodies = [(name, 1, address, data, 0) for name, (address, data) in sections.items()]
    if relocation:
        symbols = len(bodies) + 2
        bodies.append((".rel.rodata", 9, 0, struct.pack(">II", relocation[0], 1 << 8 | 2), symbols))
        bodies.append((".symtab", 2, 0, bytes(16) + struct.pack(">IIIBBH", 0, relocation[1], 0, 0, 0, 0), 0))
    names = b"\0" + b"".join(name.encode() + b"\0" for name, *_ in bodies) + b".shstrtab\0"
    bodies.append((".shstrtab", 3, 0, names, 0))
    blob, headers = bytearray(52), [bytes(40)]
    for name, kind, address, data, link in bodies:
        headers.append(struct.pack(">10I", names.index(name.encode() + b"\0"), kind, 0, address, len(blob), len(data),
                                   link, 0, 4, 0))
        blob += data + bytes(-len(data) % 4)
    blob[:6] = b"\x7fELF\x01\x02"
    struct.pack_into(">I", blob, 0x20, len(blob))
    struct.pack_into(">HHH", blob, 0x2E, 40, len(headers), len(headers) - 1)
    return bytes(blob) + b"".join(headers)


class GuestTests(unittest.TestCase):
    """The C of guest/*.c, moved onto the handheld runtime."""

    def test_guest_c_uses_this_runtimes_names(self):
        source = ('#include "lambo_guest_calls.h"\n#include "funcs.h"\n'
                  "RECOMP_FUNC void f(uint8_t* rdram, recomp_context* ctx) {\n    osRecvMesg_recomp(rdram, ctx);\n}\n")
        adapted = miyoo.adapt_guest(source)
        self.assertTrue(adapted.startswith('#include "recomp.h"\n#include "lambo_hle.h"\n#include "guest_funcs.h"\n'))
        self.assertIn("hle_osRecvMesg(rdram, ctx);", adapted)
        self.assertNotIn("_recomp(", adapted)

    def test_guest_c_with_other_includes_is_refused(self):
        with self.assertRaises(SystemExit):
            miyoo.adapt_guest('#include "something_else.h"\n')

    def test_guest_constants_keep_their_addresses(self):
        address, data = miyoo.guest_data(elf({".recomp_patch": (0x80801000, bytes(16)),
                                              ".rodata": (0x80802002, b"abc"), ".data": (0x80802008, b"defg")}))
        self.assertEqual(address, 0x80802000)
        self.assertEqual(data, b"\0\0abc\0\0\0defg")

    def test_a_constant_that_points_at_guest_code_is_refused(self):
        sections = {".recomp_patch": (0x80801000, bytes(16)), ".rodata": (0x80802000, bytes(4))}
        self.assertEqual(miyoo.guest_data(elf(sections, (0x80802000, 0x80802000)))[1], bytes(4))
        with self.assertRaises(SystemExit):
            miyoo.guest_data(elf(sections, (0x80802000, 0x80801004)))

    def test_setup_builds_the_guest_sources_with_the_games_own_options_screen(self):
        setup = (ROOT / "miyoo/tools/setup.sh").read_text(encoding="utf-8")
        self.assertIn("--define LAMBO_STOCK_OPTIONS", setup)
        self.assertIn("#ifdef LAMBO_STOCK_OPTIONS", (ROOT / "guest/native_options.c").read_text(encoding="utf-8"))
        self.assertLess(setup.index("gen_miyoo_recomp.py\" --guest"), setup.index("opt_miyoo_recomp.py"))


if __name__ == "__main__":
    unittest.main()
