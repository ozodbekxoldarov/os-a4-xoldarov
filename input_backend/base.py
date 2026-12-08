"""Kiritish qatlami interfeysi: klaviatura, sichqoncha tugmasi, kursor, skroll.

Har bir backend faqat 5 ta past darajadagi metodni yozadi (_start, _key, _button, _motion,
_scroll). Bosilgan tugmalarni kuzatish va release_all() shu yerda umumiy.
"""
import threading
import time
from abc import ABC, abstractmethod

from .keymap import BUTTONS, KEYS


class InputBackend(ABC):
    name = "base"

    def __init__(self, log=print):
        self.log = log
        self.state = "idle"          # idle | connecting | ready | failed
        self.error = ""
        self._keys_down = []         # bosilgan tugmalar (tartib bilan)
        self._buttons_down = set()
        self._lock = threading.RLock()

    # ---------------- ulanish ----------------
    @property
    def ready(self) -> bool:
        return self.state == "ready"

    def start_async(self):
        """Fon oqimida ulanadi (ruxsat dialogi kutilganda video qotmasin)."""
        if self.state != "idle":
            return
        self.state = "connecting"
        threading.Thread(target=self._start_safe, daemon=True, name=f"{self.name}-start").start()

    def start(self) -> bool:
        self.state = "connecting"
        self._start_safe()
        return self.ready

    def _start_safe(self):
        try:
            self._start()
            self.state = "ready"
            self.log(f"Kiritish tayyor: {self.name}")
        except Exception as e:  # ruxsat berilmadi, qurilma yo'q va h.k.
            self.error = str(e)
            self.state = "failed"
            self.log(f"Kiritish ({self.name}) ulanmadi: {e}")

    # ---------------- backend yozadigan qism ----------------
    @abstractmethod
    def _start(self): ...

    @abstractmethod
    def _key(self, name: str, down: bool): ...

    @abstractmethod
    def _button(self, name: str, down: bool): ...

    @abstractmethod
    def _motion(self, dx: float, dy: float): ...

    @abstractmethod
    def _scroll(self, steps: int): ...

    def _close(self):
        pass

    # ---------------- umumiy API ----------------
    def _guard(self, fn, *args) -> bool:
        if not self.ready:
            return False
        with self._lock:
            try:
                fn(*args)
                return True
            except Exception as e:
                self.error = str(e)
                self.state = "failed"
                self.log(f"Kiritish xatosi ({self.name}): {e}")
                return False

    def key_down(self, name: str) -> bool:
        if name not in KEYS:
            raise KeyError(f"Noma'lum tugma: {name}")
        ok = self._guard(self._key, name, True)
        if ok and name not in self._keys_down:
            self._keys_down.append(name)
        return ok

    def key_up(self, name: str) -> bool:
        ok = self._guard(self._key, name, False)
        if name in self._keys_down:
            self._keys_down.remove(name)
        return ok

    def is_down(self, name: str) -> bool:
        return name in self._keys_down

    def combo(self, *names, gap=0.02) -> bool:
        """Tugmalarni ketma-ket bosib, teskari tartibda qo'yib yuboradi. Masalan combo("Alt", "Tab")."""
        if not self.ready:
            return False
        ok = True
        for n in names:
            ok = self.key_down(n) and ok
            time.sleep(gap)
        for n in reversed(names):
            ok = self.key_up(n) and ok
            time.sleep(gap)
        return ok

    def button_down(self, name="left") -> bool:
        if name not in BUTTONS:
            raise KeyError(f"Noma'lum tugma: {name}")
        ok = self._guard(self._button, name, True)
        if ok:
            self._buttons_down.add(name)
        return ok

    def button_up(self, name="left") -> bool:
        ok = self._guard(self._button, name, False)
        self._buttons_down.discard(name)
        return ok

    def click(self, name="left") -> bool:
        ok = self.button_down(name)
        time.sleep(0.02)
        return self.button_up(name) and ok

    def pointer_motion(self, dx: float, dy: float) -> bool:
        return self._guard(self._motion, float(dx), float(dy))

    def scroll(self, steps: int) -> bool:
        """Vertikal skroll (g'ildirak chertishlari). steps > 0 = pastga."""
        steps = int(steps)
        return bool(steps) and self._guard(self._scroll, steps)

    def release_all(self):
        """Bosib turilgan barcha tugmalarni qo'yib yuborish (xavfsizlik)."""
        for b in list(self._buttons_down):
            self.button_up(b)
        for k in reversed(list(self._keys_down)):
            self.key_up(k)

    def close(self):
        try:
            self.release_all()
        finally:
            try:
                self._close()
            except Exception:
                pass


class ChainBackend(InputBackend):
    """Bir nechta backendni tartib bilan sinaydi, birinchi ishlaganini ishlatadi."""

    name = "auto"

    def __init__(self, candidates, log=print):
        super().__init__(log)
        self.candidates = list(candidates)
        self.active = None

    def _start(self):
        errors = []
        for b in self.candidates:
            b._start_safe()
            if b.ready:
                self.active = b
                self.name = f"auto/{b.name}"
                return
            errors.append(f"{b.name}: {b.error}")
        raise RuntimeError("hech biri ishlamadi -> " + " | ".join(errors))

    def _key(self, name, down):
        self.active._key(name, down)

    def _button(self, name, down):
        self.active._button(name, down)

    def _motion(self, dx, dy):
        self.active._motion(dx, dy)

    def _scroll(self, steps):
        self.active._scroll(steps)

    def _close(self):
        if self.active is not None:
            self.active._close()
