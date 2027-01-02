"""Keep the guest sources on one set of types, records and global names."""
from collections import defaultdict
from pathlib import Path
import re
import unittest

from tests.guest_names import service_names

ROOT = Path(__file__).resolve().parents[1]
GUEST = ROOT / "guest"
SOURCES = sorted([*GUEST.glob("*.[ch]"), *GUEST.glob("os/*.[ch]")])
# Host record, guest record, and the guest name of each field the host names.
HOST_RECORDS = [
    ("Vehicle", "LamboVehicleRecord", {
        "flags": "flags", "model": "model", "facing_x": "facing_x", "facing_z": "facing_z",
        "parent_object": "parent_object", "velocity_x": "velocity_x", "velocity_y": "velocity_y",
        "velocity_z": "velocity_z", "engine_speed": "engine_speed",
        "channel": "channel", "category": "category", "position": "position_x", "speed": "speed",
        "brake_demand": "brake_demand", "gear_state": "gear", "throttle_demand": "throttle_demand",
        "brake_latch": "brake_latch", "steering_demand": "steering_demand",
        "steering_accumulator": "steering_accumulator", "light": "light",
        "physics_scratch": "tire_grip"}),
    ("Racer", "LamboRacerRecord", {
        "active": "active", "status": "status", "rank": "rank", "place": "place", "lap": "lap",
        "checkpoint_lap": "checkpoint_lap", "route": "route", "waypoint": "waypoint", "progress": "progress",
        "in_tunnel": "in_tunnel", "wander_ticks": "wander_ticks", "wander_step": "wander_step", "pace_whole": "pace_whole", "pit_view": "pit_view", "fuel": "fuel"}),
    ("TrackHeader", "LamboTrackHeader", {
        "segments": "segment_list", "visibility": "visibility_list", "waypoints": "waypoint_list",
        "sectors": "sector_list", "vertices": "vertex_list", "starts": "starts",
        "environments": "environments", "sky_textures": "sky_textures"}),
    ("Environment", "LamboEnvironment", {"near_fog": "near_fog", "far_fog": "far_fog", "fog_color": "fog_color"}),
    ("StartRecord", "LamboStartRecord", {"x": "x", "y": "y", "z": "z", "heading": "heading", "route": "route"}),
    ("VisibilityRow", "LamboVisibilityRow", {"segment": "segment"}),
    ("TrackSegment", "LamboTrackSegment", {"road": "road"}),
]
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


def repeated_addresses():
    """Each address that a macro binds and that another line writes again."""
    found = defaultdict(list)
    for path in sorted(GUEST.glob("*.[ch]")):
        source = re.sub(r"/\*.*?\*/", " ", text(path), flags=re.DOTALL).replace("\\\n", " ")
        for line in source.split("\n"):
            macro = re.match(r"\s*#define\s+(\w+)", line)
            # 0x80000000 is the segment bit in address arithmetic, not a global.
            for address in set(re.findall(r"\b0x8(?!0{7})[0-9a-fA-F]{7}(?=u?\b)", line)):
                found[int(address, 16)].append((path.name, macro[1] if macro else None))
    return {address for address, places in found.items()
            if len(places) > 1 and any(name for _, name in places)}


def layout(source, record):
    """Field offsets of a C record that has only base types and other records."""
    source = re.sub(r"/\*.*?\*/|//[^\n]*", "", source, flags=re.DOTALL)
    constants = {name: int(value, 0) for name, value in
                 re.findall(r"#define (\w+) (0x[0-9a-fA-F]+|\d+)u?\s", source)}
    widths = {"s8": 1, "u8": 1, "s16": 2, "u16": 2, "s32": 4, "u32": 4, "f32": 4, "float": 4,
              "int8_t": 1, "uint8_t": 1, "int16_t": 2, "uint16_t": 2, "int32_t": 4, "uint32_t": 4}

    def measure(name):
        if name in widths:
            return {}, widths[name], widths[name]
        body = re.search(r"typedef struct(?: \w+)? \{([^}]*)\} " + name + ";", source)[1]
        offsets, offset, alignment = {}, 0, 1
        for kind, pointer, fields in re.findall(r"(?:const )?(\w+)\s+(\*?)([^;]+);", body):
            _, size, align = ({}, 4, 4) if pointer else measure(kind)
            alignment = max(alignment, align)
            for field, dimensions in re.findall(r"(\w+)((?:\[\w+\])*)\s*(?:,|$)", fields):
                offset = -(-offset // align) * align
                offsets[field] = offset
                count = 1
                for dimension in re.findall(r"\w+", dimensions):
                    count *= constants[dimension] if dimension in constants else int(dimension, 0)
                offset += size * count
        return offsets, -(-offset // alignment) * alignment, alignment

    offsets, size, _ = measure(record)
    return offsets, size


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
        for name in ("Vehicle", "Racer", "Part", "Engine", "Waypoint", "Route", "Sector", "RaceTime", "TrackHeader",
                     "StartRecord", "Environment", "TrackSegment", "CarShape", "CarModel", "PitPlace", "Pad", "Puff",
                     "Mark", "SkidVertex", "LapRecords", "MatrixRow"):
            with self.subTest(record=name):
                self.assertEqual(sum(len(re.findall(rf"\}} {name};", text(path))) for path in SOURCES), 1)

    def test_each_global_is_bound_to_one_name(self):
        # A role alias such as `#define trail scratch_vehicle` names no address.
        self.assertEqual({hex(address): names for (_, address), names in bindings().items() if len(names) > 1}, {})

    def test_every_address_is_written_once(self):
        self.assertEqual({hex(address) for address in repeated_addresses()}, set(),
                         "give the address one name in a header and use that")

    def test_records_are_read_by_field(self):
        for path in SOURCES:
            with self.subTest(source=path.name):
                self.assertNotRegex(text(path), r"track_header\s*\+")
                self.assertNotRegex(text(path), r"0x809[0-9a-f]{5}u \+ [^\n]*\* 0x(?:84|10c)\b")

    def test_host_records_match_the_guest(self):
        records = text(GUEST / "race_records.h") + text(GUEST / "race_world.h")
        host = "".join(text(ROOT / "src" / name) for name in
                       ("lambo_vehicle.h", "lambo_race_field.h", "lambo_track.h"))
        for guest_name, host_name, fields in HOST_RECORDS:
            guest_offsets, guest_size = layout(records, guest_name)
            host_offsets, host_size = layout(host, host_name)
            with self.subTest(record=host_name):
                self.assertEqual(host_size, guest_size)
            for host_field, guest_field in fields.items():
                with self.subTest(record=host_name, field=host_field):
                    self.assertEqual(host_offsets[host_field], guest_offsets[guest_field])
            named = {field for field in host_offsets if not field.startswith("unknown_")}
            self.assertEqual(named, set(fields))

    def test_the_mirror_reads_the_guest_globals_that_it_names(self):
        names = {place.split(":")[1]: address for (_, address), places in bindings().items() for place in places}
        source = text(ROOT / "src/lambo_mirror.cpp")
        read = re.findall(r"^constexpr std::uint32_t \w+ = 0x([0-9A-Fa-f]{8})u; +// (\w+)", source, re.MULTILINE)
        self.assertEqual({"task_index", "matrix_index", "light_count", "display_list_cursor", "task_matrices"},
                         {name for _, name in read})
        for address, name in read:
            with self.subTest(name=name):
                self.assertEqual(names[name], int(address, 16))
        # No address and no layout number beside them.
        self.assertEqual(len(read), len(re.findall(r"\b0x80[0-9A-Fa-f]{6}u", source)))
        self.assertNotRegex(source, r"0x1[cC]0")

    def test_the_course_reads_the_guest_globals_that_it_names(self):
        names = {place.split(":")[1]: address for (_, address), places in bindings().items() for place in places}
        read = re.findall(r"^constexpr std::uint32_t \w+ = 0x([0-9A-Fa-f]{8})u; +// (\w+)",
                          text(ROOT / "src/lambo_course.cpp"), re.MULTILINE)
        self.assertEqual({"race_circuit", "race_reversed", "viewport", "display_list_cursor", "race_phase", "pause_menu"},
                         {name for _, name in read})
        for address, name in read:
            with self.subTest(name=name):
                self.assertEqual(names[name], int(address, 16))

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

    def test_function_names_stand_for_one_registered_symbol(self):
        names = service_names()
        self.assertEqual(len(names), len(set(names.values())))
        registered = set(re.findall(r'name = "(\w+)"', text(ROOT / "lamborghini.syms.toml")))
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
