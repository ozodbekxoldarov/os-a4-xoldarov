"""Holat mashinasi chaqiradigan amallar: ovoz, media, ilova, oyna, skroll, zoom, kursor.

Ovoz va media uchun Wayland'da eng ishonchli yo'l to'g'ridan-to'g'ri tizim buyruqlari:
wpctl (PipeWire), playerctl (bo'lmasa MPRIS D-Bus orqali busctl, u ham bo'lmasa media tugmasi).
"""
import shutil
import subprocess
import time
from pathlib import Path

APP_DIRS = [
    Path("/usr/share/applications"),
    Path("/var/lib/snapd/desktop/applications"),
    Path("/var/lib/flatpak/exports/share/applications"),
    Path.home() / ".local/share/flatpak/exports/share/applications",
    Path.home() / ".local/share/applications",
]

SWIPE_COMBOS = {
    "window_next": ("Alt", "Tab"),
    "window_prev": ("Alt", "Shift", "Tab"),
    "workspace_left": ("Ctrl", "Alt", "Left"),
    "workspace_right": ("Ctrl", "Alt", "Right"),
}


def _run(cmd, timeout=3):
    try:
        r = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
        return r.returncode == 0, r.stdout
    except (OSError, subprocess.TimeoutExpired):
        return False, ""


def find_desktop_file(prefixes):
    for d in APP_DIRS:
        if d.is_dir():
            for p in sorted(d.glob("*.desktop")):
                if any(p.name.lower().startswith(pre.lower()) for pre in prefixes):
                    return p
    return None


class SystemActions:
    def __init__(self, backend, cfg: dict, log=print, dry_run=False):
        self.backend = backend
        self.cfg = cfg
        self.log = log
        self.dry_run = dry_run
        self.last_message = ""
        self.last_message_t = 0.0
        self._overview_open = False
        self._last_wait_log = -1e9

    # ---------------- yordamchilar ----------------
    def _say(self, text, log=True):
        self.last_message, self.last_message_t = text, time.monotonic()
        if log:
            self.log(text)

    def _input(self):
        """Tayyor backend yoki None (tayyor bo'lmasa sababini vaqti-vaqti bilan aytadi)."""
        b = self.backend
        if self.dry_run:
            return None
        if b is None:
            return None
        if b.ready:
            return b
        if b.state == "idle":
            b.start_async()
        now = time.monotonic()
        if now - self._last_wait_log > 5:
            self._last_wait_log = now
            msg = "ruxsat kutilmoqda (dialogda 'Allow'/'Ruxsat' bosing)" if b.state == "connecting" \
                else f"kiritish ishlamayapti: {b.error}"
            self._say(f"Klaviatura/sichqoncha: {msg}")
        return None

    def _dry(self, text, log=True):
        self._say(f"[sinov] {text}", log)

    # ---------------- ovoz va media ----------------
    def volume(self, steps: int):
        pct = abs(steps) * self.cfg["volume"]["percent"]
        if self.dry_run:
            return self._dry(f"ovoz {'+' if steps > 0 else '-'}{pct}%")
        if steps > 0:
            _run(["wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "0"])
            ok, _ = _run(["wpctl", "set-volume", "-l", "1.0", "@DEFAULT_AUDIO_SINK@", f"{pct}%+"])
        else:
            ok, _ = _run(["wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", f"{pct}%-"])
        self._say(f"Ovoz {'+' if steps > 0 else '-'}{pct}%" if ok else "Ovozni o'zgartirib bo'lmadi (wpctl)")

    def mute_toggle(self):
        if self.dry_run:
            return self._dry("ovoz o'chirish/yoqish")
        ok, _ = _run(["wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "toggle"])
        self._say("Ovoz: o'chirish/yoqish" if ok else "Mute ishlamadi (wpctl)")

    def play_pause(self):
        if self.dry_run:
            return self._dry("musiqa play/pause")
        if shutil.which("playerctl"):
            ok, _ = _run(["playerctl", "play-pause"])
            if ok:
                return self._say("Musiqa: play/pause")
        ok, out = _run(["busctl", "--user", "list", "--no-legend"])
        players = [ln.split()[0] for ln in out.splitlines()
                   if ln.startswith("org.mpris.MediaPlayer2.")] if ok else []
        if players:
            ok, _ = _run(["busctl", "--user", "call", players[0], "/org/mpris/MediaPlayer2",
                          "org.mpris.MediaPlayer2.Player", "PlayPause"])
            if ok:
                return self._say("Musiqa: play/pause")
        b = self._input()
        if b is not None and b.combo("AudioPlay"):
            return self._say("Musiqa: play/pause (media tugmasi)")
        self._say("Ijro etilayotgan pleyer topilmadi")

    def open_telegram(self):
        if self.dry_run:
            return self._dry("Telegram ochish")
        path = find_desktop_file(self.cfg["apps"]["telegram"])
        if path is None:
            return self._say("Telegram topilmadi")
        ok, _ = _run(["gio", "launch", str(path)], timeout=10)
        self._say("Telegram ochildi" if ok else "Telegramni ochib bo'lmadi")

    def notify(self, text):
        self._say(text)
        if self.cfg.get("notify") and shutil.which("notify-send"):
            _run(["notify-send", "-a", "Jarvis", "Jarvis", text])

    # ---------------- oynalar ----------------
    @staticmethod
    def overview_active():
        """GNOME Overview hozir ochiqmi (GNOME Shell'dan so'raladi). Bilib bo'lmasa None."""
        ok, out = _run(["gdbus", "call", "--session", "--dest", "org.gnome.Shell",
                        "--object-path", "/org/gnome/Shell", "--method",
                        "org.freedesktop.DBus.Properties.Get", "org.gnome.Shell", "OverviewActive"],
                       timeout=1)
        if not ok:
            return None
        if "true" in out:
            return True
        if "false" in out:
            return False
        return None

    def overview(self, open_: bool):
        """Barcha oynalar (GNOME Overview, Super). Haqiqiy holat GNOME'dan so'raladi, shuning uchun
        overview boshqa yo'l bilan (sichqoncha, Esc, Super) yopilgan bo'lsa ham to'g'ri ishlaydi."""
        if self.dry_run:
            return self._dry("barcha oynalar" if open_ else "oynalar ro'yxatini yopish")
        b = self._input()
        if b is None:
            return
        active = self.overview_active()
        if active is None:                  # GNOME javob bermadi: o'zimiz eslab qolgan holat
            active = self._overview_open
        if open_ == active:
            self._overview_open = active
            return self._say("Oynalar ro'yxati allaqachon ochiq" if active else "Oynalar ro'yxati ochiq emas")
        if b.combo("Super"):
            self._overview_open = open_
            self._say("Barcha oynalar" if open_ else "Oynalar ro'yxati yopildi")
        else:
            self._say("Tugma bosib bo'lmadi")

    def window_step(self, forward: bool):
        """Alt'ni ushlab turib Tab (yoki Shift+Tab): GNOME oyna tanlagichi ochiq turadi."""
        if self.dry_run:
            return self._dry("keyingi oyna" if forward else "oldingi oyna")
        b = self._input()
        if b is None:
            return
        if not b.is_down("Alt"):
            b.key_down("Alt")
        ok = b.combo("Tab") if forward else b.combo("Shift", "Tab")
        self._overview_open = False
        self._say(("Keyingi oyna" if forward else "Oldingi oyna") if ok else "Tugma bosib bo'lmadi")

    def window_release(self):
        """Alt qo'yib yuboriladi: tanlangan oyna ochiladi."""
        if self.dry_run:
            return self._dry("oyna tanlandi")
        b = self.backend
        if b is not None and b.ready and b.is_down("Alt"):
            b.key_up("Alt")
            self._say("Oyna tanlandi")

    # ---------------- klaviatura / sichqoncha ----------------
    def swipe(self, direction: str):
        action = self.cfg["swipe"].get(direction, "none")
        if self.dry_run:
            return self._dry(f"siltash {direction} -> {action}")
        if action == "none":
            return
        if action in ("overview", "overview_close"):
            return self.overview(action == "overview")
        b = self._input()
        if b is None:
            return
        combo = SWIPE_COMBOS.get(action)
        if combo is None:
            return self._say(f"Noma'lum siltash amali: {action}")
        self._overview_open = False
        names = {"window_next": "Keyingi oyna", "window_prev": "Oldingi oyna",
                 "workspace_left": "Chap ish stoli", "workspace_right": "O'ng ish stoli"}
        self._say(names[action] if b.combo(*combo) else "Tugma bosib bo'lmadi")

    def scroll(self, steps: int):
        if self.dry_run:
            return self._dry(f"skroll {steps:+d}", log=False)
        b = self._input()
        if b is not None and b.scroll(steps):
            self._say("Skroll", log=False)

    def zoom(self, steps: int):
        if self.dry_run:
            return self._dry(f"zoom {steps:+d}")
        b = self._input()
        if b is None:
            return
        if self.cfg["zoom"]["method"] == "ctrl_keys":
            key = "equal" if steps > 0 else "minus"
            ok = all(b.combo("Ctrl", key) for _ in range(abs(steps)))
        else:  # ctrl_scroll: Ctrl + g'ildirak (yuqoriga = kattalashtirish)
            ok = b.key_down("Ctrl")
            try:
                ok = b.scroll(-steps) and ok
            finally:
                b.key_up("Ctrl")
        self._say(("Zoom +" if steps > 0 else "Zoom -") if ok else "Zoom ishlamadi")

    def pointer_move(self, dx: float, dy: float):
        if self.dry_run:
            return
        b = self._input()
        if b is not None:
            b.pointer_motion(dx, dy)

    def button(self, name: str, down: bool):
        if self.dry_run:
            state = "bosildi" if down else "qo'yib yuborildi"
            return self._dry(f"{name} tugma {state}")
        b = self._input()
        if b is not None:
            (b.button_down if down else b.button_up)(name)
            self._say(f"{'Drag boshlandi' if down else 'Drag tugadi'}" if name == "left" else f"{name} tugma")

    def click(self, name: str):
        if self.dry_run:
            return self._dry(f"{name} klik")
        b = self._input()
        if b is not None and b.click(name):
            self._say("Chap klik" if name == "left" else "O'ng klik")

    def release_all(self):
        if self.backend is not None and self.backend.ready:
            self.backend.release_all()
