"""Testlar uchun: sintetik qo'l nuqtalari, soxta amallar, to'liq sikl simulyatsiyasi."""
import math
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
if ROOT not in sys.path:
    sys.path.insert(0, ROOT)

from config import load_config                   # noqa: E402
from gestures import Controller, HandTracker     # noqa: E402

FPS = 30
SCALE = 500.0     # normal koordinata -> piksel

WRIST = (0.50, 0.90)
MCP = {"index": (0.42, 0.62), "middle": (0.50, 0.60), "ring": (0.58, 0.62), "pinky": (0.65, 0.66)}
BASE = {"index": 5, "middle": 9, "ring": 13, "pinky": 17}
THUMB_OUT = [(0.44, 0.84), (0.34, 0.76), (0.26, 0.69), (0.18, 0.62)]       # yon tomonga ochiq
THUMB_IN = [(0.46, 0.84), (0.44, 0.78), (0.45, 0.74), (0.46, 0.70)]        # kaftga yig'ilgan
THUMB_UP = [(0.44, 0.84), (0.40, 0.72), (0.39, 0.60), (0.38, 0.46)]        # tik yuqoriga
THUMB_SIDE = [(0.44, 0.84), (0.34, 0.82), (0.24, 0.81), (0.14, 0.80)]      # gorizontal

POSES = {   # poza -> (ochiq barmoqlar, bosh barmoq nuqtalari)
    "fist": (set(), THUMB_IN),
    "point": ({"index"}, THUMB_IN),
    "cursor": ({"index"}, THUMB_OUT),
    "two": ({"index", "middle"}, THUMB_IN),
    "three": ({"index", "middle", "ring"}, THUMB_IN),
    "palm": ({"index", "middle", "ring", "pinky"}, THUMB_IN),
    "shaka": ({"pinky"}, THUMB_OUT),
    "thumb_up": (set(), THUMB_UP),
}


def make_hand(pose="palm", angle=0.0, mirror=False, scale=1.0, shift=(0.0, 0.0),
              pinch=False, pinch_middle=False, thumb=None, bent_pinch=False):
    """21 ta (x, y, z) piksel nuqta. pinch=True: bosh barmoq uchi ko'rsatkich uchida."""
    up, thumb_pts = POSES[pose]
    if thumb is not None:
        thumb_pts = thumb
    pts = [(0.0, 0.0)] * 21
    pts[0] = WRIST
    pts[1:5] = list(thumb_pts)
    for name, (mx, my) in MCP.items():
        b = BASE[name]
        pts[b] = (mx, my)
        if name in up:
            pts[b + 1], pts[b + 2], pts[b + 3] = (mx, my - 0.13), (mx, my - 0.22), (mx, my - 0.30)
        else:
            pts[b + 1], pts[b + 2], pts[b + 3] = (mx, my - 0.11), (mx, my - 0.05), (mx, my + 0.03)
    if pinch:
        tx, ty = pts[8]
        pts[4] = (tx - 0.02, ty + 0.02)
    if pinch_middle:
        # o'ng klik: o'rta barmoq egilib bosh barmoqqa tegadi, uchi kaftdan uzoqda
        pts[10], pts[11], pts[12] = (0.50, 0.48), (0.47, 0.43), (0.44, 0.47)
        pts[4] = (0.42, 0.49)
    if bent_pinch:
        # pinch paytidagi real holat: ko'rsatkich egilib bosh barmoqqa tegadi (burchak bo'yicha "yopiq",
        # lekin uchi kaftdan uzoqda)
        pts[6], pts[7], pts[8] = (0.42, 0.50), (0.38, 0.45), (0.34, 0.50)
        pts[1:5] = [(0.44, 0.84), (0.38, 0.74), (0.34, 0.63), (0.32, 0.53)]
    cx, cy = WRIST
    a = math.radians(angle)
    out = []
    for x, y in pts:
        x, y = x - cx, y - cy
        if mirror:
            x = -x
        x, y = x * math.cos(a) - y * math.sin(a), x * math.sin(a) + y * math.cos(a)
        out.append(((cx + x * scale + shift[0]) * SCALE, (cy + y * scale + shift[1]) * SCALE, 0.0))
    return out


class FakeActions:
    """Holat mashinasi chaqirgan amallarni yozib boradi."""

    def __init__(self):
        self.calls = []

    def __getattr__(self, name):
        def record(*args):
            self.calls.append((name,) + args)
        return record

    def names(self):
        return [c[0] for c in self.calls]

    def total(self, name):
        return sum(c[1] for c in self.calls if c[0] == name)

    def count(self, name):
        return sum(1 for c in self.calls if c[0] == name)


class Sim:
    """To'liq sikl: nuqtalar -> kuzatuv + filtr -> holat mashinasi -> amallar."""

    def __init__(self, cfg=None):
        self.cfg = cfg or load_config(None)
        self.actions = FakeActions()
        self.log = []
        self.ctrl = Controller(self.cfg, self.actions, self.log.append)
        self.tracker = HandTracker(self.cfg["filter"], self.cfg["gestures"],
                                   lost_sec=self.cfg["timing"]["lost_sec"])
        self.frame = 0

    def step(self, *hands):
        t = self.frame / FPS
        self.frame += 1
        tracked = self.tracker.update([(lm, "") for lm in hands], t)
        self.ctrl.update(tracked, t)
        return tracked

    def hold(self, frames, *hands):
        for _ in range(frames):
            self.step(*hands)

    def path(self, frames, factory):
        """factory(k) -> qo'llar ro'yxati, k: 0..1."""
        for i in range(frames):
            self.step(*factory(i / max(frames - 1, 1)))

    def empty(self, frames):
        for _ in range(frames):
            self.step()

    @property
    def mode(self):
        return self.ctrl.mode.value
