"""Qo'llarni kadrdan kadrga kuzatish: har bir qo'lga doimiy id, alohida filtr va histerezis.

MediaPipe qo'llarni har kadrda har xil tartibda qaytarishi mumkin. Biz ularni oldingi
kadrdagi o'rniga eng yaqin bo'yicha moslaymiz, shunda filtrlar va holatlar aralashmaydi.
"""
from dataclasses import dataclass, field
from typing import List, Optional, Sequence

from filters import PointFilter

from . import geometry as g
from .hand_state import HandAnalyzer, HandFeatures


@dataclass
class TrackedHand:
    id: int
    features: HandFeatures
    landmarks: Optional[list] = None     # filtrlangan nuqtalar (piksel)
    handedness: str = ""


@dataclass
class _Track:
    id: int
    filters: list           # harakat uchun (silliq)
    pose_filters: list      # poza uchun (tez)
    analyzer: HandAnalyzer
    center: tuple = (0.0, 0.0)
    palm: float = 100.0
    last_seen: float = 0.0
    handedness: str = ""


class HandTracker:
    def __init__(self, filter_cfg: dict, gestures_cfg: dict, max_hands: int = 2,
                 lost_sec: float = 0.3, match_palms: float = 2.5):
        self.filter_cfg = filter_cfg
        self.gestures_cfg = gestures_cfg
        self.max_hands = max_hands
        self.lost_sec = lost_sec
        self.match_palms = match_palms
        self._tracks: List[_Track] = []
        self._next_id = 1

    def _new_track(self) -> _Track:
        fc = self.filter_cfg
        tr = _Track(
            id=self._next_id,
            filters=[PointFilter(fc["min_cutoff"], fc["beta"], fc["d_cutoff"]) for _ in range(21)],
            pose_filters=[PointFilter(fc["pose_min_cutoff"], fc["pose_beta"], fc["d_cutoff"])
                          for _ in range(21)],
            analyzer=HandAnalyzer(self.gestures_cfg),
        )
        self._next_id += 1
        self._tracks.append(tr)
        return tr

    def update(self, detections: Sequence, t: float) -> List[TrackedHand]:
        """detections: [(landmarks_px, handedness), ...]. Shu kadrda ko'ringan qo'llarni qaytaradi."""
        self._tracks = [tr for tr in self._tracks if t - tr.last_seen <= self.lost_sec]

        dets = []
        for lm, hand in detections[: self.max_hands]:
            dets.append((lm, hand, g.palm_center(lm), g.palm_size(lm)))

        # eng yaqin juftlarni ochko'z usulda moslash
        pairs = []
        for di, (_, _, c, palm) in enumerate(dets):
            for tr in self._tracks:
                d = g.dist(c, tr.center)
                if d <= self.match_palms * max(palm, tr.palm):
                    pairs.append((d, di, tr))
        pairs.sort(key=lambda p: p[0])
        assigned, used = {}, set()
        for _, di, tr in pairs:
            if di in assigned or tr.id in used:
                continue
            assigned[di] = tr
            used.add(tr.id)

        out = []
        for di, (lm, hand, c, palm) in enumerate(dets):
            tr = assigned.get(di)
            if tr is None:
                if len(self._tracks) >= self.max_hands:
                    # eski, eng uzoq ko'rinmagan izni almashtiramiz
                    self._tracks.sort(key=lambda x: x.last_seen)
                    self._tracks.pop(0)
                tr = self._new_track()
            filtered = [f(p, t) for f, p in zip(tr.filters, lm)]
            fast = [f(p, t) for f, p in zip(tr.pose_filters, lm)]
            feats = tr.analyzer.analyze(fast, filtered)
            tr.center, tr.palm, tr.last_seen, tr.handedness = feats.center, feats.palm, t, hand
            out.append(TrackedHand(tr.id, feats, filtered, hand))
        return out
