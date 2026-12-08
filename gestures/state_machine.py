"""Ishoralar holat mashinasi: bir vaqtda faqat bitta rejim faol.

Rejimlar:
  SLEEP  - uxlash: faqat "2 qo'l ochiq kaft" tinglanadi (uyg'otish)
  IDLE   - tayyor: yangi rejimga kirish yoki statik ishorani kutish
  VOLUME - ☝️  qo'lni yuqoriga/pastga -> ovoz
  SCROLL - ✌️  qo'l tezligiga proporsional skroll
  SWITCH - ✋ ochiq kaft: sekin o'ngga/chapga surish = oyna tanlash (Alt+Tab ushlab turiladi),
           yuqoriga = barcha oynalar, pastga = yopish; musht = tanlangan oynani ochish
  SWIPE  - 3 barmoq siltash -> oynalar / ish stollari (ixtiyoriy, eski usul)
  CURSOR - bosh barmoq + ko'rsatkich (L shakl) -> kursor, pinch = klik/drag
  ZOOM   - 2 qo'lda pinch, qo'llarni uzoqlashtirish/yaqinlashtirish

Xavfsizlik:
  ✊ musht -> faol rejim darhol to'xtaydi (pinch/drag paytidan tashqari)
  qo'l `lost_sec` dan uzoq ko'rinmasa -> bosilgan hamma tugma qo'yib yuboriladi
"""
import math
from enum import Enum

from . import geometry as g
from .motion import SwipeDetector


class Mode(str, Enum):
    SLEEP = "SLEEP"
    IDLE = "IDLE"
    CURSOR = "CURSOR"
    SCROLL = "SCROLL"
    SWIPE = "SWIPE"
    VOLUME = "VOLUME"
    ZOOM = "ZOOM"
    SWITCH = "SWITCH"


ONE_HAND_MODES = (Mode.CURSOR, Mode.SCROLL, Mode.SWIPE, Mode.VOLUME, Mode.SWITCH)
POSE_MODE = {"point": Mode.VOLUME, "two": Mode.SCROLL, "three": Mode.SWIPE, "cursor": Mode.CURSOR,
             "palm": Mode.SWITCH}
MOVING_MODES = (Mode.SWIPE, Mode.SWITCH)   # tez harakatda poza miltillasa ham hisoblashda davom etadi
MODE_POSE = {m: p for p, m in POSE_MODE.items()}
STATIC_POSES = {"thumb_up": "play_pause", "shaka": "open_telegram"}
NEUTRAL_POSES = ("fist", "unknown")


class HoldTrigger:
    """Qiymat qancha vaqtdan beri o'zgarmayotganini o'lchaydi; bitta ushlashda bir marta 'otadi'."""

    def __init__(self):
        self.value = None
        self.since = 0.0
        self.fired = False

    def update(self, value, t):
        if value != self.value:
            self.value, self.since, self.fired = value, t, False

    def held(self, t) -> float:
        return t - self.since

    def try_fire(self, value, hold, t) -> bool:
        if self.value == value and not self.fired and t - self.since >= hold:
            self.fired = True
            return True
        return False


class Controller:
    def __init__(self, cfg: dict, actions, log=print):
        self.cfg = cfg
        self.T = cfg["timing"]
        self.actions = actions
        self.log = log
        self.mode = Mode.IDLE
        self.primary_id = None
        self.last_pose = None
        self.last_two = None
        self._pose = HoldTrigger()
        self._two = HoldTrigger()
        self._last_seen = None
        self._present = False
        self._exit_since = None
        self._last_static = -1e9
        self._last_two_static = -1e9
        self._state = {}

    # ------------------------------------------------------------------ rejim almashtirish
    def _set_mode(self, mode, t, hand=None, reason=""):
        old = self.mode
        if old == mode:
            return
        if old == Mode.CURSOR and self._state.get("dragging"):
            self.actions.button("left", False)
        if old == Mode.SWITCH and self._state.get("alt"):
            self.actions.window_release()        # Alt qo'yib yuboriladi -> tanlangan oyna ochiladi
        self.mode = mode
        self.primary_id = hand.id if hand is not None else None
        self._exit_since = None
        self._state = {}
        if hand is not None:
            self._init_mode(mode, hand.features, t)
        self.log(f"Rejim: {old.value} -> {mode.value}" + (f" ({reason})" if reason else ""))

    def _init_mode(self, mode, f, t):
        c = f.center
        if mode == Mode.VOLUME:
            self._state = {"prev_y": c[1], "acc": 0.0}
        elif mode == Mode.SCROLL:
            self._state = {"prev_y": c[1], "prev_t": t, "acc": 0.0}
        elif mode == Mode.SWIPE:
            s = self.cfg["swipe"]
            self._state = {"palm": f.palm,
                           "det": SwipeDetector(s["distance"], s["window"], s["cooldown"], s["dominance"])}
        elif mode == Mode.SWITCH:
            # o'rinlar kaft birligida; langar (anchor) har qadamdan keyin suriladi
            self._state = {"palm": f.palm, "ax": c[0] / f.palm, "ay": c[1] / f.palm,
                           "alt": False, "vdone": False, "v_block": 0.0}
        elif mode == Mode.CURSOR:
            # rejimga kirishda pinch allaqachon bo'lsa, u qo'yib yuborilmaguncha klik hisoblanmaydi
            self._state = {"prev": c, "prev_t": t, "pi_prev": f.pinch_index, "pm_prev": f.pinch_middle,
                           "pi_since": None, "pm_since": None, "dragging": False, "freeze_until": 0.0}

    # ------------------------------------------------------------------ asosiy sikl
    def update(self, hands, t):
        T = self.T
        if not hands:
            self._pose.update(None, t)
            self._two.update(None, t)
            self.last_pose = self.last_two = None
            if self._present and self._last_seen is not None and t - self._last_seen >= T["lost_sec"]:
                self._present = False
                if self.mode not in (Mode.IDLE, Mode.SLEEP):
                    self._set_mode(Mode.IDLE, t, reason="qo'l ko'rinmay qoldi")
                self.actions.release_all()
            return
        self._last_seen = t
        self._present = True

        two = self._two_hand_pose(hands)
        self._two.update(two, t)
        self.last_two = two

        # --- uxlash / uyg'onish
        if self.mode == Mode.SLEEP:
            if self._two.try_fire("both_palms", T["sleep_hold"], t):
                self._set_mode(Mode.IDLE, t, reason="uyg'ondi")
                self.actions.notify("Jarvis uyg'ondi")
            return
        if self._two.try_fire("both_palms", T["sleep_hold"], t):
            self._set_mode(Mode.SLEEP, t, reason="uxlash")
            self.actions.release_all()
            self.actions.notify("Jarvis uxlash rejimida. Uyg'otish: 2 ta ochiq kaft")
            return

        # --- 2 qo'lli zoom
        if self.mode == Mode.ZOOM:
            if two == "both_pinch":
                self._exit_since = None
                self._zoom(hands)
            else:
                if self._exit_since is None:
                    self._exit_since = t
                if t - self._exit_since >= T["exit_sec"]:
                    self._set_mode(Mode.IDLE, t, reason="pinch tugadi")
            return
        if two == "both_pinch" and self._two.held(t) >= T["zoom_enter"]:
            self._set_mode(Mode.ZOOM, t, reason="2 qo'lda pinch")
            a, b = self._pair(hands)
            self._state = {"prev": self._zoom_dist(a, b), "acc": 0.0}
            return

        # --- 2 qo'lli statik: mute
        if (two == "both_fists" and t - self._last_two_static >= T["static_cooldown"]
                and self._two.try_fire("both_fists", T["mute_hold"], t)):
            self._last_two_static = t
            self.actions.mute_toggle()

        # --- bir qo'lli
        primary = self._pick_primary(hands)
        f = primary.features
        pose = f.pose
        self._pose.update(pose, t)
        self.last_pose = pose

        if self.mode in ONE_HAND_MODES:
            if primary.id != self.primary_id:
                self._set_mode(Mode.IDLE, t, reason="boshqa qo'l")
            else:
                busy = self.mode == Mode.CURSOR and (
                    f.pinch_index or f.pinch_middle or self._state.get("dragging"))
                if pose == "fist" and not busy:
                    self._set_mode(Mode.IDLE, t, reason="musht")
                    return
                if pose == MODE_POSE[self.mode] or busy:
                    self._exit_since = None
                    self._run_mode(f, t)
                    return
                # ishora o'zgardi: qisqa miltillash bo'lsa, rejimda qolamiz
                if self._exit_since is None:
                    self._exit_since = t
                # boshqa rejimning aniq pozasi barqaror turibdi -> 0.3 s kutmasdan darhol o'tamiz
                # (harakatli rejimlarda emas: u yerda qo'l tez yurganda poza miltillashi mumkin)
                nxt = POSE_MODE.get(pose)
                if (nxt is not None and nxt != self.mode and self.mode not in MOVING_MODES
                        and self._mode_enabled(nxt) and self._pose.held(t) >= T["enter_sec"]):
                    self._set_mode(nxt, t, hand=primary, reason=f"{pose}, tez o'tish")
                    return
                if t - self._exit_since < T["exit_sec"]:
                    if self.mode in MOVING_MODES:
                        self._run_mode(f, t)     # qo'l harakatlanganda poza miltillashi mumkin
                    else:
                        self._track_only(f, t)
                    return
                self._set_mode(Mode.IDLE, t, reason="ishora o'zgardi")

        if two is not None:        # 2 qo'lli ishora shakllanmoqda: bir qo'lli rejimga kirmaymiz
            return
        target = POSE_MODE.get(pose)
        if target is not None and not self._mode_enabled(target):
            target = None
        if target is not None:
            need = self.cfg["switch"]["enter_sec"] if target == Mode.SWITCH else T["enter_sec"]
            if self._pose.held(t) >= need:
                self._set_mode(target, t, hand=primary, reason=pose)
            return
        action = STATIC_POSES.get(pose)
        if (action and not self._pose.fired and self._pose.held(t) >= T["static_hold"]
                and t - self._last_static >= T["static_cooldown"]):
            self._pose.fired = True
            self._last_static = t
            getattr(self.actions, action)()

    # ------------------------------------------------------------------ yordamchilar
    def _mode_enabled(self, mode) -> bool:
        section = {Mode.CURSOR: "cursor", Mode.SWIPE: "swipe", Mode.SWITCH: "switch"}.get(mode)
        return section is None or bool(self.cfg[section].get("enabled", True))

    @staticmethod
    def _pair(hands):
        return sorted(hands, key=lambda h: h.features.palm, reverse=True)[:2]

    def _two_hand_pose(self, hands):
        if len(hands) < 2:
            return None
        a, b = self._pair(hands)
        fa, fb = a.features, b.features
        if fa.pinch_index and fb.pinch_index:
            return "both_pinch"
        if fa.pose == fb.pose == "palm":
            return "both_palms"
        if fa.pose == fb.pose == "fist":
            return "both_fists"
        return None

    def _pick_primary(self, hands):
        if self.primary_id is not None:
            for h in hands:
                if h.id == self.primary_id:
                    return h
        active = [h for h in hands if h.features.pose not in NEUTRAL_POSES]
        return max(active or hands, key=lambda h: h.features.palm)

    def _track_only(self, f, t):
        """Rejim kutish holatida: oldingi o'rinni yangilaymiz (keyin sakrash bo'lmasin)."""
        st = self._state
        if "prev_y" in st:
            st["prev_y"] = f.center[1]
        if "prev_t" in st:
            st["prev_t"] = t
        if "prev" in st:
            st["prev"] = f.center

    def _run_mode(self, f, t):
        if self.mode == Mode.VOLUME:
            self._volume(f)
        elif self.mode == Mode.SCROLL:
            self._scroll(f, t)
        elif self.mode == Mode.SWIPE:
            self._swipe(f, t)
        elif self.mode == Mode.CURSOR:
            self._cursor(f, t)
        elif self.mode == Mode.SWITCH:
            self._switch(f, t)

    # ------------------------------------------------------------------ rejimlar
    def _switch(self, f, t):
        """✋ ochiq kaft: masofaga asoslangan (tezlik shart emas) oyna tanlash."""
        st, S = self._state, self.cfg["switch"]
        palm = st["palm"]
        x, y = f.center[0] / palm, f.center[1] / palm
        dx, dy = x - st["ax"], y - st["ay"]

        # yuqoriga/pastga (oyna tanlash boshlanmagan bo'lsa). Bitta ushlashda bir necha marta mumkin:
        # yuqoriga = ochish, so'ng pastga = yopish. Har harakatdan keyin hisob nuqtasi yangilanadi.
        if not st["alt"]:
            if t >= st["v_block"] and abs(dy) >= S["vertical"] and abs(dy) >= 1.5 * abs(dx):
                st["vdone"] = True
                st["ax"], st["ay"] = x, y
                st["v_block"] = t + S["vertical_cooldown"]
                self.actions.overview(dy < 0)     # yuqoriga -> ochish, pastga -> yopish
                return
            if st["vdone"]:
                st["ax"] = x                      # overview ishlatildi: gorizontal qadam yo'q
                return

        step = S["step"]
        while dx >= step:
            self.actions.window_step(True)
            st["alt"] = True
            st["ax"] += step
            dx -= step
        while dx <= -step:
            self.actions.window_step(False)
            st["alt"] = True
            st["ax"] -= step
            dx += step
        if st["alt"]:
            st["ay"] = f.center[1] / palm         # tanlash boshlangach vertikal siljish hisobga olinmaydi
    def _volume(self, f):
        st, step = self._state, self.cfg["volume"]["step"]
        y = f.center[1]
        st["acc"] += (y - st["prev_y"]) / f.palm
        st["prev_y"] = y
        n = int(st["acc"] / step)
        if n:
            st["acc"] -= n * step
            self.actions.volume(-n)          # qo'l yuqoriga (y kamayadi) -> ovoz +

    def _scroll(self, f, t):
        st, S = self._state, self.cfg["scroll"]
        y = f.center[1]
        dt = t - st["prev_t"]
        dy = (y - st["prev_y"]) / f.palm     # kaft o'lchamida
        st["prev_y"], st["prev_t"] = y, t
        if dt <= 0:
            return
        v = dy / dt                          # kaft/soniya, + = pastga
        if abs(v) < S["deadzone"]:
            return
        amount = dy * S["gain"] * (1.0 + S["accel"] * abs(v))
        if S["natural"]:
            amount = -amount                 # qo'l pastga -> sahifa ham pastga suriladi (sensorli ekrandek)
        lim = S["max_per_frame"]
        st["acc"] = max(-lim, min(lim, st["acc"] + amount))
        n = int(st["acc"])
        if n:
            st["acc"] -= n
            self.actions.scroll(n)

    def _swipe(self, f, t):
        st = self._state
        palm = st["palm"]
        direction = st["det"].update((f.center[0] / palm, f.center[1] / palm), t)
        if direction:
            self.actions.swipe(direction)

    def _cursor(self, f, t):
        st, C = self._state, self.cfg["cursor"]
        pi, pm = f.pinch_index, f.pinch_middle

        # chap klik / drag
        if pi and not st["pi_prev"]:
            st["pi_since"] = t
            st["freeze_until"] = t + C["freeze_sec"]
        if pi and st["pi_since"] is not None and not st["dragging"] and t - st["pi_since"] >= C["drag_hold"]:
            self.actions.button("left", True)
            st["dragging"] = True
        if not pi and st["pi_prev"]:
            if st["dragging"]:
                self.actions.button("left", False)
                st["dragging"] = False
            elif st["pi_since"] is not None:
                self.actions.click("left")
            st["pi_since"] = None
            st["freeze_until"] = t + C["freeze_sec"]
        # o'ng klik
        if pm and not st["pm_prev"]:
            st["pm_since"] = t
            st["freeze_until"] = t + C["freeze_sec"]
        if not pm and st["pm_prev"]:
            if st["pm_since"] is not None and t - st["pm_since"] <= C["right_click_max"]:
                self.actions.click("right")
            st["pm_since"] = None
            st["freeze_until"] = t + C["freeze_sec"]
        st["pi_prev"], st["pm_prev"] = pi, pm

        # harakat (touchpad uslubida, nisbiy)
        c, prev, dt = f.center, st["prev"], t - st["prev_t"]
        st["prev"], st["prev_t"] = c, t
        if dt <= 0 or (t < st["freeze_until"] and not st["dragging"]):
            return
        dx, dy = (c[0] - prev[0]) / f.palm, (c[1] - prev[1]) / f.palm
        d = math.hypot(dx, dy)
        if d < C["deadzone"]:
            return
        gain = C["speed"] * (1.0 + C["accel"] * d / dt)
        self.actions.pointer_move(dx * gain, dy * gain)

    def _zoom_dist(self, a, b):
        palm = (a.features.palm + b.features.palm) / 2.0
        return g.dist(a.features.pinch_point, b.features.pinch_point) / palm

    def _zoom(self, hands):
        st, step = self._state, self.cfg["zoom"]["step"]
        a, b = self._pair(hands)
        d = self._zoom_dist(a, b)
        if d <= 1e-6 or st["prev"] <= 1e-6:
            st["prev"] = d
            return
        st["acc"] += math.log(d / st["prev"])
        st["prev"] = d
        n = int(st["acc"] / step)
        if n:
            st["acc"] -= n * step
            self.actions.zoom(n)             # + = qo'llar uzoqlashdi = kattalashtirish
