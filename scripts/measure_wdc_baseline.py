"""Measure the built-in WDC guard spans from a stock USA Circuit 1 snapshot."""
import argparse
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tools import track_bundle, track_lab  # noqa: E402


def measure(snapshot):
    document = track_lab.extract_document(snapshot)
    if document["target"]["circuit"] != 0 or document["visibility"]["row_count"] != 25:
        raise ValueError("Expected the stock USA Circuit 1 layout")
    memory = track_lab.Rdram(track_lab.read_snapshot(snapshot).rdram)
    blocks = track_bundle.extract_source(memory, document)["blocks"]
    lines = [
        "// USA Circuit 1, measured after the track loader. Each row is kind, index,",
        "// KSEG0 address, byte length and FNV-1a of the complete logical guest span.",
        "// Regenerate with scripts/measure_wdc_baseline.py and a stock Circuit 1 capture.",
    ]
    for block in blocks:
        raw = bytes.fromhex(block["before_hex"])
        lines.append(f'    {{{block["kind"]}, {block["index"]:2}, {block["address"]:#x}, '
                     f'{len(raw):5}, {track_bundle.fingerprint(raw):#018x}ULL}},')
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("snapshot", type=Path)
    args = parser.parse_args()
    sys.stdout.write(measure(args.snapshot))


if __name__ == "__main__":
    main()
