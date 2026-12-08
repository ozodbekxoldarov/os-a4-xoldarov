"""Kamera alohida oqimda o'qiladi: asosiy sikl doim eng so'nggi kadrni oladi, eski kadrlar to'planmaydi.

Manba: kamera raqami (0), telefon manzili (http://.../video, rtsp://...) yoki video fayl.
Video fayl sinov uchun: kadrlar tashlab ketilmaydi, vaqt kadr raqamidan hisoblanadi.
"""
import threading
import time


class ThreadedCamera:
    def __init__(self, source=0, width=640, height=480, fps=30, mirror=True):
        self.source = source
        self.width, self.height, self.fps = width, height, fps
        self.mirror = mirror
        self._cap = None
        self._thread = None
        self._cond = threading.Condition()
        self._frame = None
        self._t = 0.0
        self._seq = 0
        self._alive = False
        self._stop = False
        self.is_file = False
        self._file_idx = 0
        self._file_fps = 30.0

    def start(self):
        import cv2
        src = self.source
        if isinstance(src, str) and src.isdigit():
            src = int(src)
        self._cap = cv2.VideoCapture(src)
        if not self._cap.isOpened():
            raise RuntimeError(f"Kamera/manba ochilmadi: {self.source}")
        if isinstance(src, int):
            self._cap.set(cv2.CAP_PROP_FOURCC, cv2.VideoWriter_fourcc(*"MJPG"))
            self._cap.set(cv2.CAP_PROP_FRAME_WIDTH, self.width)
            self._cap.set(cv2.CAP_PROP_FRAME_HEIGHT, self.height)
            self._cap.set(cv2.CAP_PROP_FPS, self.fps)
            self._cap.set(cv2.CAP_PROP_BUFFERSIZE, 1)
        self.is_file = isinstance(src, str) and not src.lower().startswith(("http://", "https://", "rtsp://"))
        self._alive = True
        if self.is_file:
            f = self._cap.get(cv2.CAP_PROP_FPS)
            self._file_fps = f if 1 < f < 240 else 30.0
        else:
            self._thread = threading.Thread(target=self._loop, daemon=True, name="camera")
            self._thread.start()
        return self

    def _flip(self, frame):
        import cv2
        return cv2.flip(frame, 1) if self.mirror else frame

    def _loop(self):
        while not self._stop:
            ok, frame = self._cap.read()
            if not ok:
                break
            frame = self._flip(frame)
            with self._cond:
                self._frame, self._t = frame, time.perf_counter()
                self._seq += 1
                self._cond.notify_all()
        with self._cond:
            self._alive = False
            self._cond.notify_all()

    def read(self, last_seq):
        """Yangi kadrni kutadi. (seq, frame, t) yoki manba tugasa (seq, None, None)."""
        if self.is_file:
            ok, frame = self._cap.read()
            if not ok:
                return last_seq, None, None
            self._file_idx += 1
            return self._file_idx, self._flip(frame), self._file_idx / self._file_fps
        with self._cond:
            while self._alive and not self._stop and self._seq == last_seq:
                self._cond.wait(timeout=0.5)
            if self._seq == last_seq:
                return last_seq, None, None
            return self._seq, self._frame, self._t

    def close(self):
        self._stop = True
        if self._thread is not None:
            self._thread.join(timeout=1.0)
        if self._cap is not None:
            self._cap.release()
