"""1€ (One Euro) filtr: titrashni yo'qotadi, tez harakatda esa kechikmaydi.

Algoritm: Casiez, Roussel, Vogel, "1€ Filter: A Simple Speed-based Low-pass Filter
for Noisy Input in Interactive Systems", CHI 2012. Bu kod algoritm asosida qayta yozilgan.

G'oya: harakat sekin bo'lsa kesish chastotasi past (kuchli silliqlash, titrash yo'q),
tez bo'lsa yuqori (kam silliqlash, kechikish yo'q).
  min_cutoff - tinch holatdagi silliqlash (kichik = silliqroq, lekin kechikadi)
  beta       - tezlikka sezgirlik (katta = tez harakatda kamroq kechikish)
"""
import math


def _alpha(cutoff: float, dt: float) -> float:
    tau = 1.0 / (2.0 * math.pi * cutoff)
    return 1.0 / (1.0 + tau / dt)


class OneEuroFilter:
    def __init__(self, min_cutoff: float = 1.0, beta: float = 0.0, d_cutoff: float = 1.0):
        if min_cutoff <= 0 or d_cutoff <= 0:
            raise ValueError("cutoff musbat bo'lishi kerak")
        self.min_cutoff = min_cutoff
        self.beta = beta
        self.d_cutoff = d_cutoff
        self.reset()

    def reset(self):
        self._x = None
        self._dx = 0.0
        self._t = None

    def __call__(self, x: float, t: float) -> float:
        if self._t is None:
            self._x, self._t, self._dx = x, t, 0.0
            return x
        dt = t - self._t
        if dt <= 0:
            return self._x
        a_d = _alpha(self.d_cutoff, dt)
        dx = (x - self._x) / dt
        self._dx = a_d * dx + (1.0 - a_d) * self._dx
        cutoff = self.min_cutoff + self.beta * abs(self._dx)
        a = _alpha(cutoff, dt)
        self._x = a * x + (1.0 - a) * self._x
        self._t = t
        return self._x


class PointFilter:
    """Bitta nuqta (x, y, z) uchun uchta 1€ filtr."""

    def __init__(self, min_cutoff=1.0, beta=0.0, d_cutoff=1.0):
        self._f = [OneEuroFilter(min_cutoff, beta, d_cutoff) for _ in range(3)]

    def reset(self):
        for f in self._f:
            f.reset()

    def __call__(self, p, t):
        return tuple(f(v, t) for f, v in zip(self._f, p))
