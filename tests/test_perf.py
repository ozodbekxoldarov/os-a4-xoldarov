"""Profil moduli."""
import time
import unittest

import helpers  # noqa: F401  (sys.path)

from perf import Profiler


class ProfilerTests(unittest.TestCase):
    def test_disabled_is_silent(self):
        lines = []
        p = Profiler(False, lines.append, every=0.0)
        with p.stage("mediapipe"):
            pass
        p.frame(time.perf_counter())
        p.tick(10)
        p.summary()
        self.assertEqual(lines, [])

    def test_report_contents(self):
        lines = []
        p = Profiler(True, lines.append, every=0.05)
        cap = time.perf_counter()
        for _ in range(3):
            with p.stage("mediapipe"):
                time.sleep(0.01)
            with p.stage("mantiq"):
                pass
            p.frame(cap)
        time.sleep(0.06)
        p.tick(6, "rejim IDLE")
        self.assertEqual(len(lines), 1)
        for word in ("kamera", "ishlov", "mediapipe", "mantiq", "kechikish", "CPU", "rejim IDLE"):
            self.assertIn(word, lines[0])
        p.summary()
        self.assertIn("mediapipe", lines[-1])


if __name__ == "__main__":
    unittest.main()
