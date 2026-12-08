"""C versiya (c/build/jarvisd) va Python versiya bir xil kirishda BIR XIL amallarni berishini tekshiradi.

Har bir ssenariy: sintetik qo'l kadrlari -> (1) Python: kuzatuv + holat mashinasi (helpers.Sim),
(2) C: kadrlar faylga yoziladi va `jarvisd --replay` bilan o'qiladi. Ikkala amallar ro'yxati
qadamma-qadam solishtiriladi (kursor siljishi esa taqriban).
"""
import os
import shutil
import subprocess
import tempfile
import unittest

from helpers import ROOT, FPS, Sim, make_hand

JARVISD = os.path.join(ROOT, "c", "build", "jarvisd")
TWO, THREE, FOUR = "two", "three", "palm"


def build_c():
    if shutil.which("make") and shutil.which("gcc"):
        subprocess.run(["make", "-C", os.path.join(ROOT, "c"), "build/jarvisd"], capture_output=True)
    return os.access(JARVISD, os.X_OK)


def moving(pose, n, dx=0.0, dy=0.0, **kw):
    return [[make_hand(pose, shift=(dx * i / (n - 1), dy * i / (n - 1)), **kw)] for i in range(n)]


def hold(n, *hands):
    return [list(hands) for _ in range(n)]


L, R = (-0.25, 0.0), (0.25, 0.0)


def zoom_hands(k, spread):
    d = 0.15 + spread * k
    return [make_hand("cursor", shift=(-d, 0), scale=0.7, pinch=True),
            make_hand("cursor", shift=(d, 0), scale=0.7, pinch=True, mirror=True)]


SCENARIOS = {
    "ovoz": hold(10, make_hand("point")) + moving("point", 30, dy=-0.4) + moving("point", 30, dy=0.4),
    "skroll": hold(10, make_hand("two")) + moving("two", 20, dy=0.3) + moving("two", 20, dy=-0.3),
    "musht_toxtatadi": hold(10, make_hand("two")) + hold(4, make_hand("fist")) + hold(15, make_hand("two")),
    "miltillash": hold(10, make_hand("two")) + hold(2, make_hand("three")) + hold(5, make_hand("two")),
    "siltash_4": sum((hold(10, make_hand("three")) + moving("three", 8, dx, dy)
                      + hold(30, make_hand("three", shift=(dx, dy))) + hold(5, make_hand("fist"))
                      for dx, dy in [(0.5, 0), (-0.5, 0), (0, -0.5), (0, 0.5)]), []),
    "kursor_klik_drag": (hold(10, make_hand("cursor")) + moving("cursor", 20, dx=0.2)
                         + hold(5, make_hand("cursor", pinch=True)) + hold(10, make_hand("cursor"))
                         + hold(25, make_hand("cursor", pinch=True)) + moving("cursor", 10, dx=0.1, pinch=True)
                         + hold(10, make_hand("cursor", shift=(0.1, 0)))
                         + hold(5, make_hand("cursor", pinch_middle=True)) + hold(10, make_hand("cursor"))),
    "kursor_pinch_poza": hold(10, make_hand("cursor")) + hold(25, make_hand("fist", bent_pinch=True)),
    "kaft_oyna_tanlash": (hold(15, make_hand("palm")) + moving("palm", 90, dx=0.6)
                          + hold(5, make_hand("fist", shift=(0.6, 0)))),
    "kaft_overview": (hold(15, make_hand("palm")) + moving("palm", 20, dy=-0.5)
                      + hold(15, make_hand("palm", shift=(0, -0.5)))
                      + [[make_hand("palm", shift=(0, -0.5 + 0.5 * i / 19))] for i in range(20)]
                      + hold(15, make_hand("palm"))),
    "statik": (hold(60, make_hand("thumb_up")) + hold(3, make_hand("fist")) + hold(20, make_hand("thumb_up"))
               + hold(20, make_hand("fist")) + hold(30, make_hand("shaka"))),
    "ikki_qol_uxlash": (hold(30, make_hand("palm", shift=L, scale=0.8), make_hand("palm", shift=R, scale=0.8))
                        + hold(30, make_hand("point"))
                        + hold(30, make_hand("palm", shift=L, scale=0.8), make_hand("palm", shift=R, scale=0.8))),
    "ikki_musht": hold(30, make_hand("fist", shift=L, scale=0.8), make_hand("fist", shift=R, scale=0.8)),
    "zoom": ([zoom_hands(0, 0)] * 10 + [zoom_hands(i / 29, 0.25) for i in range(30)]
             + [zoom_hands(1 - i / 29, 0.25) for i in range(30)]),
    "qol_yoqoldi": hold(10, make_hand("cursor")) + hold(25, make_hand("cursor", pinch=True)) + hold(15),
    "tez_otish": (hold(10, make_hand("two")) + hold(10, make_hand("cursor")) + hold(10, make_hand("point"))
                  + hold(30, make_hand("cursor"))),
}


def python_actions(frames):
    s = Sim()
    for hands in frames:
        s.step(*hands)
    python_actions.modes = [m for m in s.log if m.startswith("Rejim:")]
    out = []
    for c in s.actions.calls:
        name, args = c[0], c[1:]
        if name == "notify":
            out.append(("notify",))
        elif name == "pointer_move":
            out.append(("pointer_move", float(args[0]), float(args[1])))
        else:
            out.append((name,) + tuple(int(a) if isinstance(a, bool) else a for a in args))
    return out


def write_replay(frames, path):
    with open(path, "w") as f:
        for i, hands in enumerate(frames):
            f.write(f"F {i / FPS!r} {len(hands)}\n")
            for lm in hands:
                f.write("H - " + " ".join(repr(float(v)) for p in lm for v in p) + "\n")


def c_actions(frames):
    with tempfile.NamedTemporaryFile("w", suffix=".txt", delete=False) as tmp:
        path = tmp.name
    try:
        write_replay(frames, path)
        r = subprocess.run([JARVISD, "--replay", path, "--no-config"], capture_output=True, text=True, timeout=60)
    finally:
        os.unlink(path)
    # stderr: "HH:MM:SS Rejim: A -> B (sabab)" -> vaqtni olib tashlaymiz
    c_actions.modes = [ln.split(" ", 1)[1] for ln in r.stderr.splitlines() if " Rejim: " in ln]
    out = []
    for line in r.stdout.splitlines():
        if not line.startswith("ACTION "):
            continue
        p = line.split()[1:]
        name = p[0]
        if name == "notify":
            out.append(("notify",))
        elif name == "pointer_move":
            out.append(("pointer_move", float(p[1]), float(p[2])))
        elif name in ("volume", "scroll", "zoom"):
            out.append((name, int(p[1])))
        elif name in ("overview", "window_step"):
            out.append((name, int(p[1])))
        elif name == "button":
            out.append((name, p[1], int(p[2])))
        elif name in ("click", "swipe"):
            out.append((name, p[1]))
        else:
            out.append((name,))
    return out


@unittest.skipUnless(build_c(), "C versiya kompilyatsiya qilinmagan (make -C c)")
class ParityTests(unittest.TestCase):
    def compare(self, name, frames):
        py, cc = python_actions(frames), c_actions(frames)
        self.assertEqual(python_actions.modes, c_actions.modes, f"{name}: rejim almashinuvlari har xil")
        self.assertEqual(len(py), len(cc), f"{name}: amallar soni har xil\nPython: {py}\nC: {cc}")
        for i, (a, b) in enumerate(zip(py, cc)):
            if a[0] == "pointer_move" and b[0] == "pointer_move":
                self.assertAlmostEqual(a[1], b[1], places=3, msg=f"{name} #{i}")
                self.assertAlmostEqual(a[2], b[2], places=3, msg=f"{name} #{i}")
            else:
                self.assertEqual(a, b, f"{name} #{i}: Python {a} != C {b}")
        return py


def _make(name, frames):
    def test(self):
        acts = self.compare(name, frames)
        # ssenariy bo'sh bo'lmasin: kamida amal yoki rejim almashinuvi bo'lishi kerak
        self.assertTrue(acts or python_actions.modes, f"{name}: ssenariy hech narsa sinamadi")
    return test


for _name, _frames in SCENARIOS.items():
    setattr(ParityTests, f"test_{_name}", _make(_name, _frames))


if __name__ == "__main__":
    unittest.main()
