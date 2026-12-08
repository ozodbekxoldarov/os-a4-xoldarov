"""One Euro filtr, geometriya, histerezis va poza aniqlash."""
import random
import statistics
import unittest

from helpers import POSES, SCALE, THUMB_SIDE, make_hand  # noqa: F401  (sys.path ham sozlanadi)

from config import load_config
from filters import OneEuroFilter
from gestures import HandAnalyzer, Schmitt
from gestures import geometry as g

CFG = load_config(None)["gestures"]


def analyze(lm, frames=3):
    a = HandAnalyzer(CFG)
    f = None
    for _ in range(frames):
        f = a.analyze(lm)
    return f


class OneEuroTests(unittest.TestCase):
    def test_constant_signal(self):
        f = OneEuroFilter(1.0, 0.01)
        self.assertAlmostEqual([f(5.0, i / 30) for i in range(30)][-1], 5.0)

    def test_reduces_jitter(self):
        random.seed(0)
        raw = [100 + random.uniform(-3, 3) for _ in range(300)]
        f = OneEuroFilter(1.0, 0.01)
        out = [f(v, i / 30) for i, v in enumerate(raw)]
        self.assertLess(statistics.pstdev(out[30:]), statistics.pstdev(raw[30:]) * 0.4)

    def test_fast_motion_low_lag(self):
        f = OneEuroFilter(1.0, 0.05)
        out = [f(i * 20.0, i / 30) for i in range(30)]           # 600 px/s
        self.assertLess(abs(out[-1] - 29 * 20.0), 60)             # 3 kadrdan kam kechikish

    def test_bad_params(self):
        with self.assertRaises(ValueError):
            OneEuroFilter(0.0)


class SchmittTests(unittest.TestCase):
    def test_hysteresis_high(self):
        s = Schmitt(on=10, off=5)
        self.assertEqual([s.update(v) for v in (4, 9, 11, 8, 6, 4, 9)],
                         [False, False, True, True, True, False, False])

    def test_hysteresis_low(self):
        s = Schmitt(on=0.28, off=0.38, low_on=True)
        self.assertEqual([s.update(v) for v in (0.5, 0.3, 0.25, 0.33, 0.37, 0.40, 0.3)],
                         [False, False, True, True, True, False, False])

    def test_invalid(self):
        with self.assertRaises(ValueError):
            Schmitt(on=5, off=10)
        with self.assertRaises(ValueError):
            Schmitt(on=0.4, off=0.3, low_on=True)


class GeometryTests(unittest.TestCase):
    def test_angle(self):
        self.assertAlmostEqual(g.angle((0, 0, 0), (1, 0, 0), (2, 0, 0)), 180.0)
        self.assertAlmostEqual(g.angle((0, 1, 0), (0, 0, 0), (1, 0, 0)), 90.0)

    def test_scale_invariance(self):
        a = make_hand("cursor")
        b = make_hand("cursor", scale=0.4, shift=(0.2, -0.1))
        for fn in (g.thumb_out, g.pinch_dist, lambda lm: g.tip_reach(lm, g.INDEX)):
            self.assertAlmostEqual(fn(a), fn(b), places=4)


class PoseTests(unittest.TestCase):
    def check_all(self, **kw):
        for pose in POSES:
            if pose == "thumb_up" and ("angle" in kw or kw.get("mirror")):
                continue   # "yuqoriga" yo'nalishi rasmga bog'liq (ataylab)
            self.assertEqual(analyze(make_hand(pose, **kw)).pose, pose, f"{pose} {kw}")

    def test_upright(self):
        self.check_all()

    def test_mirrored_left_hand(self):
        self.check_all(mirror=True)

    def test_rotated(self):
        for ang in (-90, -45, 30, 60, 120, 180):
            self.check_all(angle=ang)

    def test_far_and_near(self):
        self.check_all(scale=0.35, shift=(0.1, 0.2))
        self.check_all(scale=1.5)

    def test_fist_with_sideways_thumb_is_not_thumb_up(self):
        self.assertEqual(analyze(make_hand("fist", thumb=THUMB_SIDE)).pose, "fist")

    def test_unknown_combo(self):
        lm = make_hand("palm")
        # o'rta barmoqni yig'amiz: ko'rsatkich+nomsiz+jimjiloq -> noma'lum
        lm2 = make_hand("point")
        lm2[13:17] = make_hand("palm")[13:17]
        lm2[17:21] = make_hand("palm")[17:21]
        self.assertEqual(analyze(lm2).pose, "unknown")
        self.assertEqual(analyze(lm).pose, "palm")

    def test_pinch_flags(self):
        f = analyze(make_hand("cursor", pinch=True))
        self.assertTrue(f.pinch_index)
        self.assertFalse(f.pinch_middle)
        # kursor holatida (L): o'rta barmoq yig'ilgan, bosh barmoq uning uchiga tegadi -> o'ng klik
        f = analyze(make_hand("cursor", pinch_middle=True))
        self.assertTrue(f.pinch_middle)
        self.assertFalse(f.pinch_index)
        self.assertFalse(analyze(make_hand("cursor")).pinch_index)

    def test_point_pose_is_not_middle_pinch(self):
        f = analyze(make_hand("point"))
        self.assertLess(f.pinch_middle_dist, 0.28)      # bosh barmoq o'rta barmoq uchiga yaqin...
        self.assertFalse(f.pinch_middle)                # ...lekin o'rta barmoq yig'ilgan: o'ng klik emas

    def test_fist_is_not_pinch(self):
        f = analyze(make_hand("fist"))
        self.assertLess(f.pinch_index_dist, 0.28)       # bosh barmoq ko'rsatkich uchiga yaqin...
        self.assertFalse(f.pinch_index)                 # ...lekin bu pinch emas
        self.assertFalse(f.pinch_middle)

    def test_bent_index_pinch_detected(self):
        self.assertTrue(analyze(make_hand("fist", bent_pinch=True)).pinch_index)

    def test_pinch_hysteresis_no_flicker(self):
        a = HandAnalyzer(CFG)
        base = make_hand("cursor")
        idx_tip = base[8]
        palm = g.palm_size(base)
        states = []
        # masofa 0.33 atrofida (0.28 va 0.38 orasida) tebranadi: holat o'zgarmasligi kerak
        for d in [0.5, 0.25] + [0.33 + 0.03 * (-1) ** i for i in range(20)]:
            lm = list(base)
            lm[4] = (idx_tip[0] - d * palm, idx_tip[1], 0.0)
            states.append(a.analyze(lm).pinch_index)
        self.assertFalse(states[0])
        self.assertTrue(all(states[1:]))


if __name__ == "__main__":
    unittest.main()
