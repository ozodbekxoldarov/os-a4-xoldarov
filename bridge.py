"""Ko'rish jarayoni: C dastur (c/build/jarvisd) uni bola jarayon sifatida ishga tushiradi.

Vazifasi faqat ko'rish: kamera + MediaPipe HandLandmarker. Qolgan hamma narsa (filtr, ishoralar,
holat mashinasi, klaviatura/sichqoncha, tizim amallari) C jarayonda.

Protokol (batafsil: c/src/ipc.h):
  stdout -> C :  "F <vaqt> <qo'llar soni>"  va har qo'l uchun  "H <chap/o'ng> x0 y0 z0 ... x20 y20 z20"
  stdin  <- C :  "S <rejim> <id> <ikki_qo'l> <kiritish> <xabar>",  "P <id> <poza> <cx> <cy> <pinch> <barmoqlar>",  "E"

Vaqt time.perf_counter() (Linux'da CLOCK_MONOTONIC) bilan beriladi: C jarayon kechikishni shu soat
bo'yicha o'lchaydi.
"""
import argparse
import logging
import os
import signal
import sys
import threading
import time
from pathlib import Path

os.environ.setdefault("GLOG_minloglevel", "2")
os.environ.setdefault("TF_CPP_MIN_LOG_LEVEL", "2")

ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT))

from config import load_config  # noqa: E402
from vision import HandDetector, ThreadedCamera, ensure_model  # noqa: E402

log = logging.getLogger("bridge").info


class CState:
    """C jarayondan kelgan oxirgi holat (alohida oqimda o'qiladi)."""

    def __init__(self):
        self.lock = threading.Lock()
        self.mode, self.primary, self.two, self.input, self.msg = "IDLE", 0, "-", "?", ""
        self.hands = []

    def reader(self, stream, stop):
        pending = []
        cur = None
        for line in stream:
            line = line.rstrip("\n")
            if line.startswith("S "):
                parts = line.split(" ", 5)
                cur = (parts[1], int(parts[2]), parts[3], parts[4], parts[5] if len(parts) > 5 else "")
                pending = []
            elif line.startswith("P "):
                p = line.split()
                pending.append((int(p[1]), p[2], float(p[3]), float(p[4]), float(p[5]), p[6]))
            elif line == "E" and cur is not None:
                with self.lock:
                    self.mode, self.primary, self.two, self.input, self.msg = cur
                    self.hands = pending
        stop.set()      # stdin yopildi: C jarayon tugadi


def draw(frame, dets, st: CState, fps):
    import cv2
    from vision.overlay import CONNECTIONS, CYAN, GREEN, RED, WHITE, YELLOW, _text

    h, w = frame.shape[:2]
    for d in dets:
        pts = [(int(p[0]), int(p[1])) for p in d.landmarks]
        for a, b in CONNECTIONS:
            cv2.line(frame, pts[a], pts[b], GREEN, 2)
        for p in pts:
            cv2.circle(frame, p, 3, WHITE, -1)
    with st.lock:
        mode, primary, two, inp, msg, hands = st.mode, st.primary, st.two, st.input, st.msg, list(st.hands)
    for hid, pose, cx, cy, pinch, fingers in hands:
        color = YELLOW if hid == primary else CYAN
        _text(frame, f"#{hid} {pose} [{fingers}]", (int(cx) - 60, int(cy) + 70), 0.55, color)
        _text(frame, f"pinch {pinch:.2f}", (int(cx) - 60, int(cy) + 90), 0.5, WHITE)
    cv2.rectangle(frame, (0, 0), (w, 34), (0, 0, 0), -1)
    _text(frame, f"{mode}  (C)", (10, 25), 0.8, RED if mode == "SLEEP" else GREEN, 2)
    if two != "-":
        _text(frame, two, (190, 24), 0.6, CYAN)
    _text(frame, f"input: {inp}", (w - 330, 24), 0.5, WHITE)
    _text(frame, f"{fps:4.0f} FPS", (w - 110, 24), 0.6, YELLOW)
    if msg:
        _text(frame, msg, (10, h - 15), 0.7, YELLOW, 2)
    if mode == "SLEEP":
        _text(frame, "UXLASH REJIMI - 2 kaft bilan uyg'oting", (w // 2 - 230, h // 2), 0.8, RED, 2)
    return frame


def main():
    ap = argparse.ArgumentParser(description="Jarvis ko'rish jarayoni (jarvisd uchun)")
    ap.add_argument("--config")
    ap.add_argument("--debug", action="store_true")
    ap.add_argument("--source")
    ap.add_argument("--max-seconds", type=float, default=0)
    args = ap.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(asctime)s [ko'rish] %(message)s", datefmt="%H:%M:%S",
                        stream=sys.stderr)

    stop = threading.Event()
    signal.signal(signal.SIGINT, signal.SIG_IGN)            # Ctrl+C ni C jarayon boshqaradi
    signal.signal(signal.SIGTERM, lambda *_: stop.set())

    cfg = load_config(args.config)
    if args.source is not None:
        cfg["camera"]["source"] = args.source
    m = cfg["model"]
    model_path = Path(m["path"])
    if not model_path.is_absolute():
        model_path = ROOT / model_path
    ensure_model(model_path, m["url"], log)
    detector = HandDetector(model_path, m["num_hands"], m["min_detection_confidence"],
                            m["min_presence_confidence"], m["min_tracking_confidence"])
    c = cfg["camera"]
    cam = ThreadedCamera(c["source"], c["width"], c["height"], c["fps"], c["mirror"]).start()

    st = CState()
    threading.Thread(target=st.reader, args=(sys.stdin, stop), daemon=True).start()
    out = sys.stdout
    idle_fps, idle_after = cfg["performance"]["idle_fps"], cfg["performance"]["idle_after"]

    if args.debug:
        import cv2
    fps, last_run = 0.0, None
    last_hand_t = last_detect_t = None
    dets = []
    t_start = time.perf_counter()
    seq = 0
    log("ishga tushdi (kamera + MediaPipe)")
    try:
        while not stop.is_set():
            seq, frame, t = cam.read(seq)
            if frame is None:
                log("kamera kadr bermayapti yoki video tugadi")
                break
            # moslashuvchan FPS: qo'l ko'rinmasa yoki C uxlash rejimida bo'lsa, kamroq ishlaymiz
            idle = idle_fps > 0 and (st.mode == "SLEEP" or last_hand_t is None or t - last_hand_t > idle_after)
            if not idle or last_detect_t is None or t - last_detect_t >= 1.0 / idle_fps:
                dets = detector.detect(frame, t * 1000.0)
                last_detect_t = t
                if dets:
                    last_hand_t = t
                lines = [f"F {t:.6f} {len(dets)}"]
                for d in dets:
                    nums = " ".join(f"{v:.3f}" for p in d.landmarks for v in p)
                    lines.append(f"H {d.handedness or '-'} {nums}")
                try:
                    out.write("\n".join(lines) + "\n")
                    out.flush()
                except BrokenPipeError:
                    break
                now = time.perf_counter()
                if last_run is not None and now > last_run:
                    inst = 1.0 / (now - last_run)
                    fps = 0.9 * fps + 0.1 * inst if fps else inst
                last_run = now
            if args.debug:
                draw(frame, dets, st, fps)
                cv2.imshow("Jarvis (C)", frame)
                key = cv2.waitKey(1) & 0xFF
                if key in (ord("q"), 27) or cv2.getWindowProperty("Jarvis (C)", cv2.WND_PROP_VISIBLE) < 1:
                    break
            if args.max_seconds and time.perf_counter() - t_start >= args.max_seconds:
                break
    finally:
        cam.close()
        detector.close()
        if args.debug:
            cv2.destroyAllWindows()
        try:
            out.close()
        except BrokenPipeError:
            pass


if __name__ == "__main__":
    main()
