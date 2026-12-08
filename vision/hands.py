"""MediaPipe HandLandmarker (Tasks API, 2 ta qo'l) -> piksel koordinatalaridagi 21 ta nuqta."""
from dataclasses import dataclass
from typing import List


@dataclass
class Detection:
    landmarks: list        # 21 ta (x, y, z) piksel; z x masshtabida
    handedness: str        # "Left" / "Right" (MediaPipe bahosi)
    score: float


class HandDetector:
    def __init__(self, model_path, num_hands=2, min_detection_confidence=0.6,
                 min_presence_confidence=0.6, min_tracking_confidence=0.5):
        import mediapipe as mp
        from mediapipe.tasks import python as mp_python
        from mediapipe.tasks.python import vision

        self._mp = mp
        options = vision.HandLandmarkerOptions(
            base_options=mp_python.BaseOptions(model_asset_path=str(model_path)),
            running_mode=vision.RunningMode.VIDEO,
            num_hands=num_hands,
            min_hand_detection_confidence=min_detection_confidence,
            min_hand_presence_confidence=min_presence_confidence,
            min_tracking_confidence=min_tracking_confidence,
        )
        self._landmarker = vision.HandLandmarker.create_from_options(options)
        self._last_ms = -1

    def detect(self, frame_bgr, t_ms: float) -> List[Detection]:
        import cv2
        h, w = frame_bgr.shape[:2]
        rgb = cv2.cvtColor(frame_bgr, cv2.COLOR_BGR2RGB)
        image = self._mp.Image(image_format=self._mp.ImageFormat.SRGB, data=rgb)
        ms = max(int(t_ms), self._last_ms + 1)      # vaqt faqat o'sishi kerak
        self._last_ms = ms
        res = self._landmarker.detect_for_video(image, ms)
        out = []
        for i, hand in enumerate(res.hand_landmarks or []):
            label, score = "", 0.0
            if res.handedness and i < len(res.handedness) and res.handedness[i]:
                label = res.handedness[i][0].category_name
                score = res.handedness[i][0].score
            out.append(Detection([(p.x * w, p.y * h, p.z * w) for p in hand], label, score))
        return out

    def close(self):
        self._landmarker.close()
