"""Check the built-in native output against the standalone course converter."""
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from scripts.measure_wdc_baseline import measure
from tools import track_bundle, track_lab, wdc_courses


def main():
    donor = os.environ.get("WDC_ROM")
    baseline = os.environ.get("LAMBO_WDC_STOCK_SNAPSHOT")
    if not donor or not baseline:
        print("Set WDC_ROM and LAMBO_WDC_STOCK_SNAPSHOT for the all-course comparison.")
        return 77
    assert measure(baseline) == Path("src/lambo_wdc_baseline.inc").read_text()
    rom = Path(donor).read_bytes()
    snapshot = track_lab.read_snapshot(baseline)
    document = track_lab.extract_document(baseline)
    document["track_source"] = track_bundle.extract_source(track_lab.Rdram(snapshot.rdram), document)
    with tempfile.TemporaryDirectory(prefix="wdc-test-") as tmp:
        folder = Path(tmp)
        stock = folder / "stock"
        stock.write_bytes(snapshot.rdram)
        report = folder / "hashes"
        subprocess.run([sys.argv[1], folder, donor, stock, report], check=True)
        actual = dict(line.split("\t") for line in report.read_text().splitlines())
    for record in wdc_courses.courses(rom):
        title = record[0]
        route = wdc_courses.Route(wdc_courses.course_path(rom, record))
        course = track_bundle.new_course(document, route, title)
        data = bytearray()
        for block in course["track_source"]["blocks"]:
            if block["kind"] == 0:
                for row in course["visibility"]["rows"]:
                    data.extend(b"".join(struct.pack(">h", -1 if item is None else item) for item in row))
            else:
                data.extend(bytes.fromhex(block["after_hex"]))
        expected = track_bundle.fingerprint(data)
        assert int(actual.pop(title.upper()), 16) == expected, f"native output differs for {title}"
    assert not actual
    print("All 58 course outputs match the standalone converter byte-for-byte.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
