"""Keep the recovered source readable: names instead of symbols, addresses and offsets.

The rules and the list of exceptions are in docs/guest-naming.md. An exception
needs a reason there, and one that no longer applies must be removed.
"""
from pathlib import Path
import re
import tomllib
import unittest

from tests.guest_names import service_names

ROOT = Path(__file__).resolve().parents[1]
GUEST = ROOT / "guest"
NAMES = GUEST / "function_names.h"
EMPTY = GUEST / "empty_functions.c"
GUIDE = ROOT / "docs/guest-naming.md"
C_SOURCES = [p for p in sorted([*GUEST.glob("*.[ch]"), *GUEST.glob("os/*.[ch]")]) if p not in (NAMES, EMPTY)]
ASSEMBLY = sorted(GUEST.glob("os/*.s"))

SYMBOL = r"\bfunc_[0-9A-Fa-f]{8}\b"
# Guest RAM and device registers. The start of a memory region, or a sign bit, is no address.
ADDRESS = r"\b0x(?![8aA]0000000)(?:8[0-9]|[aA][0-9a-fA-F])[0-9a-fA-F]{6}[uU]?\b"
NUMBER = r"(?:\(u32\) ?)?(?:0x[0-9a-fA-F]+|\d+)[uU]?"
LITERAL_OFFSET = "|".join((
    rf"\b[SUF](?:8|16|32|64)(?:_AT|S)\([^;,]*[+-] ?{NUMBER}\)",          # S16_AT(object + 0x54)
    rf"\*\s?\((?:const )?\w+ \*+\)\s?\(+[^;,]*[+-] ?{NUMBER}\)",          # *(s16 *)(object + 0x54)
    rf"\((?:const )?\w+ \*+\)\s?\(+\(u32\)[^;,]*[+-] ?{NUMBER}\)",       # (s16 *)((u32)object + 0x54)
))
ADDRESS_NAME = r"\b(?!func_)[A-Za-z]\w*_8[0-9A-Fa-f]{7}\b"
OFFSET_NAME = r"\b(?:field|unk|off|var|arg|sp|temp)_?[0-9A-F]{2,}\b"


def code(text):
    """C without comments, one logical line for each line that continues."""
    text = re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m[0]), text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text).replace("\\\n", " ")


def problems(text):
    """(kind, line) for each place in C source that needs forensics to read."""
    found = []
    for line in code(text).split("\n"):
        definition = re.match(r"\s*#\s*define\s+\w+", line)
        if re.search(SYMBOL, line):
            found.append(("symbol", line.strip()))
        if re.search(OFFSET_NAME, line):
            found.append(("offset name", line.strip()))
        if not definition and re.search(ADDRESS, line):
            found.append(("address", line.strip()))
        if not definition and re.search(LITERAL_OFFSET, line):
            found.append(("literal offset", line.strip()))
    return found


def assembly_problems(text):
    """A symbol may only place and export a routine; an address may only be named."""
    found = []
    for line in text.split("\n"):
        line = line.split("#")[0].rstrip()
        if re.match(r"\s*\.equ\s", line):
            continue
        if re.search(SYMBOL, line) and not re.match(r"\s*\.(?:section|globl)\s|func_\w+:$", line):
            found.append(("symbol", line.strip()))
        if re.search(ADDRESS, line):
            found.append(("address", line.strip()))
    return found


def unexplained_uses():
    """{source: names} of record fields and globals whose meaning is unknown but that code uses."""
    found = {}
    for path in C_SOURCES:
        text = code(path.read_text(encoding="utf-8"))
        names = set(re.findall(r"(?:->|\.)(unknown_[0-9a-f]+)\b", text))
        names |= set(re.findall(ADDRESS_NAME, re.sub(r"^\s*#\s*define.*", "", text, flags=re.M)))
        if names:
            found[path.relative_to(ROOT).as_posix()] = names
    return found


def documented_exceptions():
    section = GUIDE.read_text(encoding="utf-8").split("### Fields and globals", 1)[1].split("\n#", 1)[0]
    found = {}
    for source, names, reason in re.findall(r"^\| `([^`|]+)` \| ([^|]+) \| ([^|]+) \|$", section, re.M):
        assert reason.strip(), source
        found.setdefault(source, set()).update(re.findall(r"`(\w+)`", names))
    return found


class GuestReadabilityTests(unittest.TestCase):
    def test_every_recovered_function_has_a_name(self):
        registry = tomllib.loads((ROOT / "decompilation.toml").read_text(encoding="utf-8"))
        symbols = {entry["symbol"] for kind in ("replacement", "reference") for entry in registry[kind]
                   if entry["symbol"].startswith("func_")}
        empty = set(re.findall(SYMBOL, EMPTY.read_text(encoding="utf-8")))
        named = {symbol for symbol in service_names().values() if symbol.startswith("func_")}
        self.assertEqual(symbols - named - empty, set(), "add a name to guest/function_names.h")
        self.assertEqual(named - symbols, set(), "a name for a function that is not recovered")
        self.assertEqual(named & empty, set())

    def test_empty_functions_are_empty(self):
        text = code(EMPTY.read_text(encoding="utf-8"))
        for line in text.split("\n"):
            if re.search(SYMBOL, line):
                self.assertRegex(line, r"^EMPTY void func_[0-9A-F]{8}\(void\) \{\}$")

    def test_no_name_repeats_a_symbol_or_address(self):
        for name in service_names():
            self.assertNotRegex(name, r"[0-9A-Fa-f]{8}|^(?:func|sub|unk|unknown)_")

    def test_one_name_means_one_routine(self):
        # The assembly sources do not include function_names.h, so the compiler
        # cannot tell that a label there has the name of another function.
        names = service_names()
        for path in ASSEMBLY:
            text = path.read_text(encoding="utf-8")
            labels = re.findall(r"^(?:(func_\w+):\n)?(?!func_)([A-Za-z]\w*):", text, re.M)
            self.assertTrue(labels)
            for symbol, name in labels:
                with self.subTest(source=path.name, name=name):
                    self.assertIn(names.get(name), (symbol, None), "another function has this name")

    def test_each_device_register_is_written_once(self):
        found = [address.lower() for path in sorted(GUEST.glob("os/*.[ch]"))
                 for address in re.findall(r"\b0x[aA](?!0{7})[0-9a-fA-F]{7}(?=[uU]?\b)",
                                           code(path.read_text(encoding="utf-8")))]
        self.assertEqual({address for address in found if found.count(address) > 1}, set(),
                         "move the register to guest/os/device_io.h")

    def test_source_reads_without_symbols_addresses_or_offsets(self):
        for path in C_SOURCES:
            with self.subTest(source=path.relative_to(ROOT).as_posix()):
                self.assertEqual(problems(path.read_text(encoding="utf-8")), [])
        for path in ASSEMBLY:
            with self.subTest(source=path.relative_to(ROOT).as_posix()):
                text = path.read_text(encoding="utf-8")
                found = assembly_problems(text)
                self.assertEqual(found, [])
                self.assertEqual({n for n in re.findall(r"^(func_\w+):$", text, re.M)}
                                 - set(service_names().values()),
                                 {"func_8007D440", "func_8007D4E0", "func_8007D660", "func_8007D874"}
                                 if path.name == "exceptions.s" else set())

    def test_every_unknown_that_code_uses_is_a_documented_exception(self):
        self.assertEqual(unexplained_uses(), documented_exceptions())

    def test_the_checks_find_violations(self):
        for kind, line in (
            ("symbol", "    func_80066F84(1);"),
            ("offset name", "    car->field_54 = 0;"),
            ("offset name", "    D_x = unk_1C;"),
            ("address", "    write(0x800A39CCu);"),
            ("address", "static const Figure man = FIGURE(0x80226638u, 1);"),
            ("literal offset", "    x = S16_AT(object + 0x54);"),
            ("literal offset", "    x = *(s16 *)((u32)car + 84);"),
            ("literal offset", "    p = (s16 *)((u32)car + 0x54u);"),
        ):
            with self.subTest(line=line):
                self.assertIn(kind, [found for found, _ in problems(line)])
        for line in ("#define cursor U32_AT(0x800a39ccu)", "/* func_80066F84 */", "x = car->speed + 0x20;",
                     "y = S16_AT(TABLE + index * 2);", "p = (u32 *)cursor + 2;"):
            with self.subTest(line=line):
                self.assertEqual(problems(line), [])
        self.assertTrue(assembly_problems("        jal     func_8007D874"))
        self.assertTrue(assembly_problems("        li      $a0, 0xa4300000"))


if __name__ == "__main__":
    unittest.main()
