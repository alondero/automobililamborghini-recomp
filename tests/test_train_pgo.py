"""Check the replay shortening of the PGO training tool."""
import json
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import train_pgo  # noqa: E402


class TrainPgoTests(unittest.TestCase):
    def test_shortened_recordings_hold_exactly_the_requested_updates(self):
        with tempfile.TemporaryDirectory() as temporary:
            for warp, _ in train_pgo.RACES:
                source = ROOT / f"recordings/circuit-{warp[0]}-time-trial-car-0.jsonl"
                target = Path(temporary) / "short.jsonl"
                train_pgo.shorten(source, target, 350)
                records = [json.loads(line) for line in target.read_text(encoding="utf-8").splitlines()]
                self.assertEqual(records[0], json.loads(source.read_text(encoding="utf-8").splitlines()[0]))
                self.assertEqual(sum(r["frames"] for r in records if r["type"] == "run"), 350)
                self.assertEqual(records[-1], {"type": "end", "frames": 350})

    def test_training_covers_every_circuit(self):
        self.assertEqual({warp[0] for warp, _ in train_pgo.RACES}, set("123456"))


if __name__ == "__main__":
    unittest.main()
