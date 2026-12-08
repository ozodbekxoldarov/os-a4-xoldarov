"""Bitta qo'lning holati: qaysi barmoqlar ochiq, pinch bormi, qanday ishora (poza).

Har bir chegara histerezisli (Schmitt trigger): yoqilish va o'chish chegaralari har xil,
shuning uchun qiymat chegara atrofida bo'lsa ham holat miltillamaydi.
"""
from dataclasses import dataclass

from . import geometry as g


class Schmitt:
    """Histerezisli trigger.

    low_on=False: qiymat `on` dan oshsa yoqiladi, `off` dan tushsa o'chadi (on > off).
    low_on=True : qiymat `on` dan kichik bo'lsa yoqiladi, `off` dan oshsa o'chadi (on < off).
    """

    def __init__(self, on: float, off: float, low_on: bool = False):
        if low_on and not on < off:
            raise ValueError("low_on uchun on < off bo'lishi kerak")
        if not low_on and not on > off:
            raise ValueError("on > off bo'lishi kerak")
        self.on, self.off, self.low_on = on, off, low_on
        self.state = False

    def update(self, value: float) -> bool:
        if self.low_on:
            if not self.state and value < self.on:
                self.state = True
            elif self.state and value > self.off:
                self.state = False
        else:
            if not self.state and value > self.on:
                self.state = True
            elif self.state and value < self.off:
                self.state = False
        return self.state


@dataclass
class HandFeatures:
    pose: str = "unknown"            # fist|point|cursor|two|three|palm|thumb_up|shaka|unknown
    palm: float = 100.0              # kaft o'lchami (piksel)
    center: tuple = (0.0, 0.0)       # kaft markazi (piksel)
    pinch_point: tuple = (0.0, 0.0)  # bosh barmoq va ko'rsatkich uchlari o'rtasi
    pinch_index: bool = False        # bosh barmoq + ko'rsatkich tegib turibdi
    pinch_middle: bool = False       # bosh barmoq + o'rta barmoq tegib turibdi
    pinch_index_dist: float = 1.0
    pinch_middle_dist: float = 1.0
    fingers: tuple = (False, False, False, False, False)   # bosh, ko'rs, o'rta, nomsiz, jimjiloq
    thumb_up: bool = False


def classify_pose(thumb, index, middle, ring, pinky, thumb_up) -> str:
    four = (index, middle, ring, pinky)
    if four == (False, False, False, False):
        return "thumb_up" if (thumb and thumb_up) else "fist"
    if four == (True, False, False, False):
        return "cursor" if thumb else "point"     # 👆 bosh barmoq bilan (L) yoki ☝️
    if four == (True, True, False, False):
        return "two"                              # ✌️
    if four == (True, True, True, False):
        return "three"                            # 3 barmoq
    if four == (True, True, True, True):
        return "palm"                             # ✋
    if four == (False, False, False, True) and thumb:
        return "shaka"                            # 🤙
    return "unknown"


class HandAnalyzer:
    """Bitta kuzatilayotgan qo'l uchun: histerezis holatini kadrdan kadrga saqlaydi."""

    def __init__(self, cfg: dict):
        f, th, p = cfg["finger"], cfg["thumb"], cfg["pinch"]
        self._bend = {n: Schmitt(f["bend_on"], f["bend_off"]) for n in g.FINGERS}
        self._reach = {n: Schmitt(f["reach_on"], f["reach_off"]) for n in g.FINGERS}
        self._thumb_bend = Schmitt(th["bend_on"], th["bend_off"])
        self._thumb_out = Schmitt(th["out_on"], th["out_off"])
        self._thumb_up_max = th["up_max_angle"]
        self._pinch_i = Schmitt(p["on"], p["off"], low_on=True)
        self._pinch_m = Schmitt(p["on"], p["off"], low_on=True)
        self._pinch_reach = p["min_index_reach"]

    def analyze(self, lm, motion_lm=None) -> HandFeatures:
        """lm: poza uchun (tez filtrlangan) nuqtalar; motion_lm: harakat uchun (silliq) nuqtalar.

        Poza (barmoqlar, pinch) tez filtrdan olinadi -> barmoq bukilishi darhol seziladi.
        Harakat (markaz, pinch nuqtasi) silliq filtrdan -> kursor/skroll titramaydi.
        """
        motion_lm = motion_lm if motion_lm is not None else lm
        ext = {}
        for name, finger in g.FINGERS.items():
            bent_ok = self._bend[name].update(g.finger_bend(lm, finger))   # ikkalasi ham har kadr
            reach_ok = self._reach[name].update(g.tip_reach(lm, finger))   # yangilanishi shart
            ext[name] = bent_ok and reach_ok

        tb = self._thumb_bend.update(g.thumb_bend(lm))
        to = self._thumb_out.update(g.thumb_out(lm))
        thumb = tb and to
        thumb_up = thumb and g.thumb_up_angle(lm) <= self._thumb_up_max

        di = g.pinch_dist(lm, g.INDEX_TIP)
        dm = g.pinch_dist(lm, g.MIDDLE_TIP)
        pi_raw = self._pinch_i.update(di)
        pm_raw = self._pinch_m.update(dm)
        # Mushtda bosh barmoq yig'ilgan ko'rsatkich uchiga tegib turadi: bu pinch emas.
        # Haqiqiy pinchda ko'rsatkich uchi kaftdan uzoqda bo'ladi.
        pi = pi_raw and g.tip_reach(lm, g.INDEX) > self._pinch_reach
        # O'ng klik (bosh barmoq + o'rta barmoq): ko'rsatkich ochiq va o'rta barmoq uchi kaftdan uzoqda.
        # Aks holda ☝️ ga o'tishda (bosh barmoq yig'ilgan o'rta barmoqqa tegadi) yolg'on o'ng klik bo'lardi.
        pm = pm_raw and ext["index"] and g.tip_reach(lm, g.MIDDLE) > self._pinch_reach and not pi

        pose = classify_pose(thumb, ext["index"], ext["middle"], ext["ring"], ext["pinky"], thumb_up)
        return HandFeatures(
            pose=pose,
            palm=g.palm_size(motion_lm),
            center=g.palm_center(motion_lm),
            pinch_point=g.midpoint(motion_lm[g.THUMB_TIP], motion_lm[g.INDEX_TIP]),
            pinch_index=pi,
            pinch_middle=pm,
            pinch_index_dist=di,
            pinch_middle_dist=dm,
            fingers=(thumb, ext["index"], ext["middle"], ext["ring"], ext["pinky"]),
            thumb_up=thumb_up,
        )
