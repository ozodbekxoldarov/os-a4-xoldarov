"""Sozlamalarni yuklash: standart qiymatlar + config.yaml (faqat o'zgartirilgan qismlar yetarli)."""
import copy
from pathlib import Path

DEFAULTS = {
    "camera": {"source": 0, "width": 640, "height": 480, "fps": 30, "mirror": True},
    "model": {
        "path": "models/hand_landmarker.task",
        "url": "https://storage.googleapis.com/mediapipe-models/hand_landmarker/"
               "hand_landmarker/float16/latest/hand_landmarker.task",
        "num_hands": 2,
        "min_detection_confidence": 0.6,
        "min_presence_confidence": 0.6,
        "min_tracking_confidence": 0.5,
    },
    "filter": {"min_cutoff": 1.5, "beta": 0.01, "d_cutoff": 1.0, "pose_min_cutoff": 4.0, "pose_beta": 0.05},
    "performance": {"idle_fps": 10, "idle_after": 1.5},
    "gestures": {
        "finger": {"bend_on": 155, "bend_off": 125, "reach_on": 1.25, "reach_off": 1.10},
        "thumb": {"bend_on": 145, "bend_off": 120, "out_on": 0.95, "out_off": 0.75, "up_max_angle": 55},
        "pinch": {"on": 0.28, "off": 0.38, "min_index_reach": 1.1},
    },
    "timing": {
        "enter_sec": 0.12, "exit_sec": 0.3, "lost_sec": 0.3,
        "static_hold": 0.35, "static_cooldown": 1.3,
        "sleep_hold": 0.8, "mute_hold": 0.6, "zoom_enter": 0.15,
    },
    "volume": {"step": 0.35, "percent": 5},
    "scroll": {"gain": 4.0, "accel": 0.3, "deadzone": 0.25, "max_per_frame": 6, "natural": True},
    "switch": {"enabled": True, "enter_sec": 0.25, "step": 0.9, "vertical": 1.2, "vertical_cooldown": 0.4},
    "swipe": {"enabled": True, "distance": 1.6, "window": 0.5, "dominance": 1.5, "cooldown": 0.8,
              "up": "overview", "down": "overview_close", "left": "window_prev", "right": "window_next"},
    "cursor": {"enabled": True, "speed": 900, "accel": 0.4, "deadzone": 0.004,
               "drag_hold": 0.4, "freeze_sec": 0.12, "right_click_max": 0.8},
    "zoom": {"step": 0.15, "method": "ctrl_scroll"},
    "apps": {"telegram": ["telegram-desktop", "org.telegram", "telegram"]},
    "input": {"backend": "auto", "token_file": "~/.local/state/jarvis/portal.token"},
    "notify": True,
}


def _merge(base: dict, over: dict, path=""):
    for k, v in over.items():
        if k not in base:
            raise KeyError(f"config.yaml: noma'lum sozlama '{path}{k}'")
        if isinstance(base[k], dict):
            if not isinstance(v, dict):
                raise TypeError(f"config.yaml: '{path}{k}' bo'lim bo'lishi kerak")
            _merge(base[k], v, f"{path}{k}.")
        else:
            base[k] = v
    return base


def load_config(path=None) -> dict:
    cfg = copy.deepcopy(DEFAULTS)
    if path and Path(path).exists():
        import yaml
        data = yaml.safe_load(Path(path).read_text(encoding="utf-8")) or {}
        if not isinstance(data, dict):
            raise TypeError("config.yaml noto'g'ri tuzilgan")
        _merge(cfg, data)
    return cfg
