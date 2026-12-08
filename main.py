"""Jarvis: veb-kamera va qo'l ishoralari bilan kompyuterni boshqarish (Ubuntu GNOME Wayland).

    python main.py              # oynasiz, fon rejimida ishlaydi
    python main.py --debug      # oyna: skelet, poza, rejim, FPS
    python main.py --dry-run    # amallar bajarilmaydi, faqat terminalga yoziladi
    python main.py --profile    # har 5 soniyada tezlik va kechikish hisoboti
"""
import argparse
import logging
import os
import signal
import time
from pathlib import Path

os.environ.setdefault("GLOG_minloglevel", "2")        # MediaPipe'ning ichki INFO yozuvlarini o'chirish
os.environ.setdefault("TF_CPP_MIN_LOG_LEVEL", "2")

from config import load_config  # noqa: E402
from gestures import Controller, HandTracker, Mode  # noqa: E402
from input_backend import SystemActions, create_backend  # noqa: E402
from perf import Profiler  # noqa: E402
from vision import HandDetector, ThreadedCamera, ensure_model  # noqa: E402

ROOT = Path(__file__).resolve().parent


def parse_args():
    ap = argparse.ArgumentParser(description="Jarvis - qo'l ishoralari bilan boshqaruv")
    ap.add_argument("--config", default=str(ROOT / "config.yaml"))
    ap.add_argument("--debug", action="store_true", help="oyna ochish (skelet, poza, rejim, FPS)")
    ap.add_argument("--dry-run", action="store_true", help="amallarni bajarmasdan faqat yozish")
    ap.add_argument("--profile", action="store_true", help="har 5 soniyada tezlik/kechikish hisoboti")
    ap.add_argument("--source", help="kamera raqami, telefon manzili yoki video fayl")
    ap.add_argument("--backend", choices=["auto", "portal", "uinput", "none"])
    ap.add_argument("--max-seconds", type=float, default=0, help="sinov uchun: shuncha soniyadan keyin to'xtash")
    return ap.parse_args()


def main():
    args = parse_args()
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(message)s", datefmt="%H:%M:%S")
    log = logging.getLogger("jarvis").info

    cfg = load_config(args.config)
    if args.source is not None:
        cfg["camera"]["source"] = args.source
    if args.backend:
        cfg["input"]["backend"] = args.backend

    mcfg = cfg["model"]
    model_path = Path(mcfg["path"])
    if not model_path.is_absolute():
        model_path = ROOT / model_path
    ensure_model(model_path, mcfg["url"], log)

    backend = None if args.dry_run else create_backend(cfg, log)
    actions = SystemActions(backend, cfg, log, dry_run=args.dry_run)
    ctrl = Controller(cfg, actions, log)
    tracker = HandTracker(cfg["filter"], cfg["gestures"], max_hands=mcfg["num_hands"],
                          lost_sec=cfg["timing"]["lost_sec"])
    detector = HandDetector(model_path, mcfg["num_hands"], mcfg["min_detection_confidence"],
                            mcfg["min_presence_confidence"], mcfg["min_tracking_confidence"])
    c = cfg["camera"]
    cam = ThreadedCamera(c["source"], c["width"], c["height"], c["fps"], c["mirror"]).start()
    if backend is not None:
        backend.start_async()     # GNOME ruxsat dialogi (bir marta)

    prof = Profiler(args.profile, log)
    idle_fps = cfg["performance"]["idle_fps"]
    idle_after = cfg["performance"]["idle_after"]

    stop = {"flag": False}
    signal.signal(signal.SIGTERM, lambda *_: stop.update(flag=True))
    signal.signal(signal.SIGHUP, lambda *_: stop.update(flag=True))    # terminal oynasi yopilsa ham toza to'xtaydi

    if args.debug:
        import cv2
        from vision.overlay import draw
    show_help = True
    fps, last_run = 0.0, None
    last_hand_t = last_detect_t = None
    hands = []
    t_start = t_report = time.perf_counter()
    seq = 0
    log("Jarvis ishga tushdi" + (" (SINOV: amallar bajarilmaydi)" if args.dry_run else "")
        + (". Oyna: Q - chiqish, H - yordam" if args.debug else ". To'xtatish: Ctrl+C"))
    try:
        while not stop["flag"]:
            seq, frame, t = cam.read(seq)
            if frame is None:
                log("Kamera kadr bermayapti yoki video tugadi")
                break

            # Moslashuvchan FPS: qo'l ko'rinmasa yoki uxlash rejimida MediaPipe'ni kamroq ishlatamiz
            idle = idle_fps > 0 and (ctrl.mode == Mode.SLEEP or last_hand_t is None
                                     or t - last_hand_t > idle_after)
            if not idle or last_detect_t is None or t - last_detect_t >= 1.0 / idle_fps:
                with prof.stage("mediapipe"):
                    dets = detector.detect(frame, t * 1000.0)
                with prof.stage("mantiq"):
                    hands = tracker.update([(d.landmarks, d.handedness) for d in dets], t)
                    ctrl.update(hands, t)
                last_detect_t = t
                if hands:
                    last_hand_t = t
                prof.frame(None if cam.is_file else t)
                now = time.perf_counter()
                if last_run is not None and now > last_run:
                    inst = 1.0 / (now - last_run)
                    fps = 0.9 * fps + 0.1 * inst if fps else inst
                last_run = now

            now = time.perf_counter()
            if args.debug:
                with prof.stage("chizish"):
                    state = backend.state if backend is not None else "sinov"
                    draw(frame, hands, ctrl, actions, fps, state, show_help)
                    cv2.imshow("Jarvis", frame)
                    key = cv2.waitKey(1) & 0xFF
                if key in (ord("q"), 27):
                    break
                if key == ord("h"):
                    show_help = not show_help
                if cv2.getWindowProperty("Jarvis", cv2.WND_PROP_VISIBLE) < 1:
                    break
            elif now - t_report >= 30 and not args.profile:
                t_report = now
                log(f"Ishlayapti: {fps:.0f} FPS, rejim {ctrl.mode.value}")
            prof.tick(seq, f"rejim {ctrl.mode.value}" + (" (sekin: qo'l yo'q)" if idle else ""))
            if args.max_seconds and now - t_start >= args.max_seconds:
                break
    except KeyboardInterrupt:
        log("To'xtatildi (Ctrl+C)")
    finally:
        actions.release_all()
        if backend is not None:
            backend.close()
        cam.close()
        detector.close()
        if args.debug:
            cv2.destroyAllWindows()
        prof.summary()
        log(f"Jarvis to'xtadi. O'rtacha FPS: {fps:.0f}")


if __name__ == "__main__":
    main()
