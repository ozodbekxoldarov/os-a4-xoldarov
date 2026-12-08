"""Harakatni aniqlash: siltash (swipe)."""
from collections import deque
from typing import Optional, Tuple


class SwipeDetector:
    """Qo'lni chapga/o'ngga/yuqoriga/pastga tez siltashni aniqlaydi.

    Pozitsiya istalgan birlikda bo'lishi mumkin (biz kaft o'lchamida beramiz).
    Ekran ko'zgu ko'rinishida: x o'sishi = o'ngga, y o'sishi = pastga.
    """

    def __init__(self, distance=1.6, window=0.5, cooldown=0.8, dominance=1.5):
        self.distance = distance
        self.window = window
        self.cooldown = cooldown
        self.dominance = dominance
        self._pts = deque()
        self._blocked_until = -1e9

    def reset(self):
        self._pts.clear()

    def update(self, pos: Optional[Tuple[float, float]], t: float) -> Optional[str]:
        if pos is None:
            self._pts.clear()
            return None
        self._pts.append((t, pos[0], pos[1]))
        while self._pts and t - self._pts[0][0] > self.window:
            self._pts.popleft()
        if t < self._blocked_until or len(self._pts) < 3:
            return None
        _, x0, y0 = self._pts[0]
        dx, dy = pos[0] - x0, pos[1] - y0
        ax, ay = abs(dx), abs(dy)
        if ax >= self.distance and ax >= self.dominance * ay:
            return self._fire(t, "right" if dx > 0 else "left")
        if ay >= self.distance and ay >= self.dominance * ax:
            return self._fire(t, "down" if dy > 0 else "up")
        return None

    def _fire(self, t, direction):
        self._blocked_until = t + self.cooldown
        self._pts.clear()
        return direction
