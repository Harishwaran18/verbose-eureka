import pathlib
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from simulator.server import Simulator  # noqa: E402

TEMPO_KEYS = {"slowH", "midH", "fastH", "fastL", "midL", "slowL"}


class SnapshotTests(unittest.TestCase):
    def test_shape(self):
        sim = Simulator(seed=1)
        sim._step(1.0)
        snapshot = sim.snapshot()

        self.assertEqual(len(snapshot["nodes"]), 3)
        self.assertIn("totals", snapshot)
        self.assertIn("birdie", snapshot)
        self.assertIn("tempo", snapshot)
        self.assertEqual(set(snapshot["tempo"]) & TEMPO_KEYS, TEMPO_KEYS)
        self.assertEqual(snapshot["frame"]["size"], 22)
        self.assertEqual(snapshot["legacy"]["size"], 4)
        self.assertEqual(len(snapshot["frame"]["hex"].split()), 22)
        self.assertEqual(len(snapshot["legacy"]["hex"].split()), 4)
        self.assertGreaterEqual(snapshot["totals"]["occupancy"], 0)

    def test_counts_are_consistent(self):
        sim = Simulator(seed=2)
        for _ in range(120):
            sim._step(1.0)
        for node in sim.snapshot()["nodes"]:
            self.assertGreaterEqual(node["in"], 0)
            self.assertGreaterEqual(node["out"], 0)
            self.assertEqual(node["occupancy"], max(0, node["in"] - node["out"]))

    def test_inject(self):
        sim = Simulator(seed=3)
        added = sim.inject(5, zone=2)
        self.assertEqual(added, 5)
        self.assertEqual(len(sim.nodes[1].visitors), 5)
        self.assertEqual(sim.inject(0), 0)


class BirdieTests(unittest.TestCase):
    def test_sings_after_quiet(self):
        sim = Simulator(seed=4)
        sim.arrival_rate = 0
        for node in sim.nodes:
            node.visitors.clear()
            node.counter.reset()
            node.in_total = 0
            node.out_total = 0
        for _ in range(130):
            sim._step(1.0)
        self.assertEqual(sim.birdie.state, "singing")
        self.assertGreater(sim.birdie.song_s, 5.0)

    def test_motion_stops_song(self):
        sim = Simulator(seed=5)
        sim.control({"birdie": "sing"})
        sim._step(1.0)
        self.assertEqual(sim.birdie.state, "singing")
        sim.control({"birdie": "motion"})
        sim._step(3.0)
        self.assertEqual(sim.birdie.state, "quiet")

    def test_bucket_saturates(self):
        sim = Simulator(seed=6)
        for _ in range(20):
            sim.birdie.step(1.0, 0.0, True, 12)
        self.assertLessEqual(sim.birdie.bucket_acc, 15)


class TempoTests(unittest.TestCase):
    def test_score_bounds(self):
        sim = Simulator(seed=7)
        for _ in range(60):
            sim._step(1.0)
        self.assertGreaterEqual(sim.tempo.score, 0)
        self.assertLessEqual(sim.tempo.score, 100)
        self.assertIn(sim.tempo.band, {"slow", "medium", "fast"})


if __name__ == "__main__":
    unittest.main()
