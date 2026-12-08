"""Zaxira backend: Linux yadrosining virtual kiritish qurilmasi (/dev/uinput), python-evdev orqali.

Wayland'ning har qanday muhitida ishlaydi (yadro darajasida), lekin /dev/uinput ga yozish
huquqi kerak. Standart holatda u faqat root'ga ochiq: README dagi udev qoidasiga qarang.
"""
import os

from .base import InputBackend
from .keymap import BUTTONS, KEYS

UINPUT = "/dev/uinput"


class UInputBackend(InputBackend):
    name = "uinput"

    def __init__(self, log=print):
        super().__init__(log)
        self._ui = None
        self._e = None
        self._rx = self._ry = 0.0     # kasr qoldiqlari (uinput faqat butun son qabul qiladi)

    def _start(self):
        if not os.path.exists(UINPUT):
            raise RuntimeError(f"{UINPUT} yo'q (sudo modprobe uinput)")
        if not os.access(UINPUT, os.W_OK):
            raise RuntimeError(f"{UINPUT} ga yozish huquqi yo'q (README: udev qoidasi)")
        try:
            from evdev import UInput, ecodes
        except ImportError as e:
            raise RuntimeError("python-evdev o'rnatilmagan: pip install evdev") from e
        self._e = ecodes
        keys = sorted({k.evdev for k in KEYS.values()} | set(BUTTONS.values()))
        caps = {ecodes.EV_KEY: keys, ecodes.EV_REL: [ecodes.REL_X, ecodes.REL_Y, ecodes.REL_WHEEL]}
        self._ui = UInput(caps, name="jarvis-virtual-input")

    def _emit(self, etype, code, value):
        self._ui.write(etype, code, value)
        self._ui.syn()

    def _key(self, name, down):
        self._emit(self._e.EV_KEY, KEYS[name].evdev, 1 if down else 0)

    def _button(self, name, down):
        self._emit(self._e.EV_KEY, BUTTONS[name], 1 if down else 0)

    def _motion(self, dx, dy):
        self._rx += dx
        self._ry += dy
        ix, iy = int(self._rx), int(self._ry)
        self._rx -= ix
        self._ry -= iy
        if ix:
            self._ui.write(self._e.EV_REL, self._e.REL_X, ix)
        if iy:
            self._ui.write(self._e.EV_REL, self._e.REL_Y, iy)
        if ix or iy:
            self._ui.syn()

    def _scroll(self, steps):
        # evdev'da REL_WHEEL > 0 = yuqoriga; bizda steps > 0 = pastga
        self._emit(self._e.EV_REL, self._e.REL_WHEEL, -steps)

    def _close(self):
        if self._ui is not None:
            self._ui.close()
            self._ui = None
