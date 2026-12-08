"""--debug oynasi: qo'l skeleti, poza, pinch qiymati, faol rejim, FPS."""
import time

import cv2

GREEN, RED, YELLOW, WHITE, GRAY, CYAN = (80, 220, 80), (60, 60, 230), (0, 220, 255), (255, 255, 255), \
    (130, 130, 130), (230, 200, 60)

CONNECTIONS = [
    (0, 1), (1, 2), (2, 3), (3, 4), (0, 5), (5, 6), (6, 7), (7, 8), (5, 9), (9, 10), (10, 11), (11, 12),
    (9, 13), (13, 14), (14, 15), (15, 16), (13, 17), (17, 18), (18, 19), (19, 20), (0, 17),
]

HELP = [
    "2 kaft 0.8s: uxlash/uyg'onish   |  musht: to'xtatish",
    "1 barmoq yuqori/past: ovoz      |  2 barmoq: skroll",
    "kaft: o'ngga/chapga sur=oyna tanlash, musht=ochish",
    "kaft yuqoriga=barcha oynalar, pastga=yopish",
    "L (bosh+ko'rs): kursor, pinch=klik, ushlash=drag",
    "2 qo'lda pinch: zoom  |  2 musht: mute",
    "bosh barmoq yuqoriga: musiqa  |  shaka: Telegram",
    "H - yordam, Q - chiqish",
]


def _text(img, s, org, scale=0.55, color=WHITE, th=1):
    cv2.putText(img, s, org, cv2.FONT_HERSHEY_SIMPLEX, scale, (0, 0, 0), th + 2)
    cv2.putText(img, s, org, cv2.FONT_HERSHEY_SIMPLEX, scale, color, th)


def draw(frame, hands, ctrl, actions, fps, backend_state, show_help=True):
    h, w = frame.shape[:2]
    for hand in hands:
        lm = hand.landmarks
        if not lm:
            continue
        active = hand.id == ctrl.primary_id
        pts = [(int(p[0]), int(p[1])) for p in lm]
        for a, b in CONNECTIONS:
            cv2.line(frame, pts[a], pts[b], YELLOW if active else GREEN, 2)
        for p in pts:
            cv2.circle(frame, p, 3, WHITE, -1)
        f = hand.features
        fingers = "".join("1" if x else "0" for x in f.fingers)
        x, y = pts[0][0] - 60, pts[0][1] + 25
        _text(frame, f"#{hand.id} {f.pose} [{fingers}]", (x, y), 0.55, CYAN)
        pin = "PINCH" if f.pinch_index else ("PINCH-O'" if f.pinch_middle else "")
        _text(frame, f"pinch {f.pinch_index_dist:.2f} {pin}", (x, y + 20), 0.5, RED if pin else WHITE)

    cv2.rectangle(frame, (0, 0), (w, 34), (0, 0, 0), -1)
    mode = ctrl.mode.value
    _text(frame, mode, (10, 25), 0.8, RED if mode == "SLEEP" else (GREEN if mode != "IDLE" else WHITE), 2)
    _text(frame, f"{fps:4.0f} FPS", (w - 110, 24), 0.6, YELLOW)
    _text(frame, f"input: {backend_state}", (w - 330, 24), 0.5, GRAY)
    if ctrl.last_two:
        _text(frame, ctrl.last_two, (160, 24), 0.6, CYAN)
    if actions.last_message and time.monotonic() - actions.last_message_t < 2.5:
        _text(frame, actions.last_message, (10, h - 15), 0.7, YELLOW, 2)
    if show_help:
        for i, line in enumerate(HELP):
            _text(frame, line, (10, 58 + i * 20), 0.45, WHITE)
    if mode == "SLEEP":
        _text(frame, "UXLASH REJIMI - 2 kaft bilan uyg'oting", (w // 2 - 230, h // 2), 0.8, RED, 2)
    return frame
