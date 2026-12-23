"""Keep the guest sources on one set of types, records and global names."""
from collections import defaultdict
from pathlib import Path
import re
import unittest

from tests.guest_names import service_names

ROOT = Path(__file__).resolve().parents[1]
GUEST = ROOT / "guest"
SOURCES = sorted([*GUEST.glob("*.[ch]"), *GUEST.glob("os/*.[ch]")])
BASE_TYPES = r"(?:[su](?:8|16|32|64)|f32|f64)"


def text(path):
    return path.read_text(encoding="utf-8")


def binding(expression):
    """(accessor, address) when a macro only names one global or array."""
    expression = expression.split("/*")[0].strip()
    address = r"\(?(0x8[0-9a-fA-F]{7})u?\)?\)?"
    match = re.fullmatch(r"([SUF]\d+(?:_AT|S))\(" + address, expression)
    if match:
        return match[1], int(match[2], 16)
    match = re.fullmatch(r"\((\*?)\((?:const )?(" + BASE_TYPES + r") ?\*\)" + address, expression)
    if match:
        return match[2].upper() + ("_AT" if match[1] else "S"), int(match[3], 16)
    return None


def bindings():
    # guest/os is the console library. The game does not link most of it, and it
    # does not use the game's names.
    found = defaultdict(list)
    for path in sorted(GUEST.glob("*.[ch]")):
        for name, expression in re.findall(r"^[ \t]*#define[ \t]+(\w+)[ \t]+(.+)$", text(path), re.MULTILINE):
            key = binding(expression)
            if key:
                found[key].append(f"{path.name}:{name}")
    return found


class GuestGlobalsTests(unittest.TestCase):
    def test_the_binding_reader_sees_every_form(self):
        for form in ("S16_AT(0x800ce794u)", "S16_AT(0x800ce794u)  /* note */", "(*(s16 *)0x800ce794u)",
                     "(*(s16*)(0x800ce794u))"):
            with self.subTest(form=form):
                self.assertEqual(binding(form), ("S16_AT", 0x800CE794))
        self.assertEqual(binding("((s16 *)0x80901100u)"), ("S16S", 0x80901100))
        self.assertIsNone(binding("S16_AT(0x800ce794u + (u32)(index))"))
        self.assertGreater(len(bindings()), 400)

    def test_base_types_and_accessors_have_one_definition(self):
        for path in SOURCES:
            if path.name == "types.h":
                continue
            with self.subTest(source=path.name):
                self.assertNotRegex(text(path), rf"typedef[^;{{]*\b{BASE_TYPES};")
                self.assertNotRegex(text(path), r"#define (?:[SUF]\d+(?:_AT|S)|HALF|UHALF)\(")

    def test_shared_records_have_one_layout(self):
        for name in ("Vehicle", "Racer", "Part", "Engine", "Waypoint", "Route", "Sector", "RaceTime"):
            with self.subTest(record=name):
                self.assertEqual(sum(len(re.findall(rf"\}} {name};", text(path))) for path in SOURCES), 1)

    def test_each_global_is_bound_to_one_name(self):
        # A role alias such as `#define trail scratch_vehicle` names no address.
        self.assertEqual({hex(address): names for (_, address), names in bindings().items() if len(names) > 1}, {})

    def test_linker_symbols_have_one_name_and_no_macro(self):
        symbols = re.findall(r"^(\w+) = (0x[0-9A-Fa-f]+);", text(GUEST / "symbols.ld"), re.MULTILINE)
        by_address = defaultdict(list)
        for name, address in symbols:
            by_address[int(address, 16)].append(name)
        self.assertEqual({hex(a): names for a, names in by_address.items() if len(names) > 1}, {})
        shared = {address for (_, address), names in bindings().items()
                  if any(name.startswith("guest_globals.h:") for name in names)}
        # menu_state is the record whose first field is menu_screen.
        self.assertEqual({hex(a): by_address[a] for a in shared & set(by_address)}, {"0x80098560": ["menu_state"]})

    def test_shared_services_name_one_registered_symbol(self):
        names = service_names()
        self.assertEqual(len(names), len(set(names.values())))
        registered = set(re.findall(r'name = "(func_[0-9A-F]{8})"', text(ROOT / "lamborghini.syms.toml")))
        self.assertEqual(set(names.values()) - registered, set())

    def test_race_tables_match_the_host_bounds(self):
        shared, host = text(GUEST / "guest_globals.h"), text(ROOT / "src/lambo_race_field.h")
        guest = {name: int(value, 16) for name, value in re.findall(r"#define (\w+) (0x809[0-9a-f]{5})u\b", shared)}
        bounds = {name: int(value, 16) for name, value in re.findall(r"#define LAMBO_FIELD_(\w+) UINT32_C\((0x[0-9A-Fa-f]+)\)", host)}
        self.assertEqual(guest["RACE_FIELD_BASE"], bounds["BASE"])
        self.assertEqual(guest["RACE_FIELD_END"], bounds["BASE"] + bounds["SIZE"])
        self.assertEqual(guest["CHANNEL_VEHICLES"], bounds["BODIES"])
        self.assertEqual(guest["RACER_TABLE"], bounds["AI"])


if __name__ == "__main__":
    unittest.main()
