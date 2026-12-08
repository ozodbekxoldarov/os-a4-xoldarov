"""Profil (--profile): har bosqich qancha vaqt olishini va umumiy kechikishni o'lchash.

Har `every` soniyada bitta qator chiqaradi:
  kamera FPS      - kamera haqiqatan nechta kadr beryapti (qorong'ida 15 ga tushishi mumkin)
  ishlov FPS      - MediaPipe nechta kadrni qayta ishladi (moslashuvchan FPS bilan kamroq bo'ladi)
  mediapipe/mantiq/chizish - har bosqichning o'rtacha vaqti (ms)
  kechikish       - kadr olingan paytdan amal bajarilguncha (ms)
  CPU             - jarayonning CPU yuklamasi (100% = 1 yadro to'liq)
"""
import time
from collections import defaultdict
from contextlib import contextmanager


class _NoStage:
    def __enter__(self):
        return self

    def __exit__(self, *exc):
        return False


_NO_STAGE = _NoStage()


class Profiler:
    def __init__(self, enabled: bool, log=print, every: float = 5.0):
        self.enabled = enabled
        self.log = log
        self.every = every
        self._reset_window(time.perf_counter(), 0)
        self._all = defaultdict(float)
        self._all_n = defaultdict(int)

    def _reset_window(self, now, seq):
        self._w_start = now
        self._w_cpu = time.process_time()
        self._w_seq = seq
        self._w_sum = defaultdict(float)
        self._w_n = defaultdict(int)
        self._w_frames = 0
        self._w_lat = []

    def stage(self, name):
        if not self.enabled:
            return _NO_STAGE
        return self._stage(name)

    @contextmanager
    def _stage(self, name):
        t0 = time.perf_counter()
        try:
            yield
        finally:
            dt = time.perf_counter() - t0
            self._w_sum[name] += dt
            self._w_n[name] += 1
            self._all[name] += dt
            self._all_n[name] += 1

    def frame(self, capture_t=None):
        """Kadr to'liq qayta ishlangach chaqiriladi. capture_t: kamera kadrni olgan payt (perf_counter)."""
        if not self.enabled:
            return
        self._w_frames += 1
        if capture_t is not None:
            self._w_lat.append(time.perf_counter() - capture_t)

    def tick(self, seq, extra=""):
        """Har kadrda chaqiriladi; vaqti kelsa hisobot chiqaradi. seq: kameraning kadr raqami."""
        if not self.enabled:
            return
        now = time.perf_counter()
        wall = now - self._w_start
        if wall < self.every:
            return
        cpu = (time.process_time() - self._w_cpu) / wall * 100.0
        parts = [f"kamera {(seq - self._w_seq) / wall:4.1f} FPS", f"ishlov {self._w_frames / wall:4.1f} FPS"]
        for name in ("mediapipe", "mantiq", "chizish"):
            n = self._w_n.get(name, 0)
            if n:
                parts.append(f"{name} {self._w_sum[name] / n * 1000:5.2f} ms")
        if self._w_lat:
            lat = sorted(self._w_lat)
            parts.append(f"kechikish {sum(lat) / len(lat) * 1000:4.0f} ms (eng ko'p {lat[-1] * 1000:3.0f})")
        parts.append(f"CPU {cpu:3.0f}%")
        if extra:
            parts.append(extra)
        self.log("PROFIL: " + " | ".join(parts))
        self._reset_window(now, seq)

    def summary(self):
        if not self.enabled or not self._all_n:
            return
        parts = [f"{k} {self._all[k] / self._all_n[k] * 1000:.2f} ms ({self._all_n[k]} marta)"
                 for k in sorted(self._all_n)]
        self.log("PROFIL (butun ish davomida o'rtacha): " + " | ".join(parts))
