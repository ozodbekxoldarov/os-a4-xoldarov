"""Tugma nomlari -> X11 keysym (portal uchun) va Linux evdev kodi (uinput uchun)."""
from collections import namedtuple

Key = namedtuple("Key", "keysym evdev")

KEYS = {
    "Alt": Key(0xFFE9, 56),          # KEY_LEFTALT
    "Shift": Key(0xFFE1, 42),        # KEY_LEFTSHIFT
    "Ctrl": Key(0xFFE3, 29),         # KEY_LEFTCTRL
    "Super": Key(0xFFEB, 125),       # KEY_LEFTMETA
    "Tab": Key(0xFF09, 15),
    "Escape": Key(0xFF1B, 1),
    "Left": Key(0xFF51, 105),
    "Right": Key(0xFF53, 106),
    "Up": Key(0xFF52, 103),
    "Down": Key(0xFF54, 108),
    "Page_Up": Key(0xFF55, 104),
    "Page_Down": Key(0xFF56, 109),
    "equal": Key(0x003D, 13),        # Ctrl+= -> kattalashtirish
    "minus": Key(0x002D, 12),        # Ctrl+- -> kichiklashtirish
    "AudioPlay": Key(0x1008FF14, 164),
    "AudioMute": Key(0x1008FF12, 113),
    "AudioLowerVolume": Key(0x1008FF11, 114),
    "AudioRaiseVolume": Key(0x1008FF13, 115),
}

BUTTONS = {"left": 0x110, "right": 0x111, "middle": 0x112}   # BTN_LEFT, BTN_RIGHT, BTN_MIDDLE
