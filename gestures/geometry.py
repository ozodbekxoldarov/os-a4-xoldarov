"""Qo'l geometriyasi: masofa, burchak, normalizatsiya.

Nuqtalar piksel koordinatalarida (x, y, z): x va y kadr piksellari, z ham x masshtabida.
Barcha masofalar kaft o'lchamiga (bilak -> o'rta barmoq asosi, 0 -> 9) bo'linadi,
shuning uchun qo'l kameradan 40 sm yoki 1.5 m uzoqlikda bo'lsa ham natija bir xil.

MediaPipe nuqtalari:
    0 bilak | 1-4 bosh barmoq | 5-8 ko'rsatkich | 9-12 o'rta | 13-16 nomsiz | 17-20 jimjiloq
    (har barmoqda: MCP, PIP, DIP, TIP;  bosh barmoqda: CMC, MCP, IP, TIP)
"""
import math

WRIST = 0
THUMB = (1, 2, 3, 4)
INDEX = (5, 6, 7, 8)
MIDDLE = (9, 10, 11, 12)
RING = (13, 14, 15, 16)
PINKY = (17, 18, 19, 20)
FINGERS = {"index": INDEX, "middle": MIDDLE, "ring": RING, "pinky": PINKY}
THUMB_TIP, INDEX_TIP, MIDDLE_TIP = 4, 8, 12


def dist(a, b) -> float:
    return math.dist(a, b)


def angle(a, b, c) -> float:
    """b nuqtadagi burchak (gradus), 3D. 180 = to'g'ri chiziq."""
    v1 = [a[i] - b[i] for i in range(len(a))]
    v2 = [c[i] - b[i] for i in range(len(c))]
    n1 = math.sqrt(sum(x * x for x in v1))
    n2 = math.sqrt(sum(x * x for x in v2))
    if n1 < 1e-9 or n2 < 1e-9:
        return 180.0
    cos = sum(x * y for x, y in zip(v1, v2)) / (n1 * n2)
    return math.degrees(math.acos(max(-1.0, min(1.0, cos))))


def palm_size(lm) -> float:
    """Kaft tayanch o'lchami: bilak -> o'rta barmoq asosi."""
    return max(dist(lm[WRIST], lm[9]), 1e-6)


def palm_center(lm):
    """Kaft markazi (x, y): barmoqlar qimirlasa ham deyarli joyida turadi."""
    idx = (0, 5, 9, 17)
    return (sum(lm[i][0] for i in idx) / 4.0, sum(lm[i][1] for i in idx) / 4.0)


def finger_bend(lm, finger) -> float:
    """PIP va DIP bo'g'imlaridagi o'rtacha burchak. ~180 = barmoq tik, ~90 dan kam = bukilgan."""
    mcp, pip, dip, tip = finger
    return (angle(lm[mcp], lm[pip], lm[dip]) + angle(lm[pip], lm[dip], lm[tip])) / 2.0


def tip_reach(lm, finger) -> float:
    """Barmoq uchining bilakdan masofasi (kaft o'lchamida). Ochiq ~1.8, yopiq ~1.0."""
    return dist(lm[WRIST], lm[finger[3]]) / palm_size(lm)


def thumb_bend(lm) -> float:
    """Bosh barmoq MCP va IP bo'g'imlaridagi o'rtacha burchak."""
    return (angle(lm[1], lm[2], lm[3]) + angle(lm[2], lm[3], lm[4])) / 2.0


def thumb_out(lm) -> float:
    """Bosh barmoq uchi -> jimjiloq asosi (17) masofasi (kaft o'lchamida). Ochiq bosh barmoqda katta."""
    return dist(lm[THUMB_TIP], lm[17]) / palm_size(lm)


def thumb_up_angle(lm) -> float:
    """Bosh barmoq (MCP -> uchi) yo'nalishining tik yuqoriga nisbatan burchagi (rasmda). 0 = tik yuqoriga."""
    dx = lm[THUMB_TIP][0] - lm[2][0]
    dy = lm[THUMB_TIP][1] - lm[2][1]
    n = math.hypot(dx, dy)
    if n < 1e-9:
        return 180.0
    return math.degrees(math.acos(max(-1.0, min(1.0, -dy / n))))


def pinch_dist(lm, tip=INDEX_TIP) -> float:
    """Bosh barmoq uchi va boshqa barmoq uchi orasidagi masofa (kaft o'lchamida)."""
    return dist(lm[THUMB_TIP], lm[tip]) / palm_size(lm)


def midpoint(a, b):
    return ((a[0] + b[0]) / 2.0, (a[1] + b[1]) / 2.0)
