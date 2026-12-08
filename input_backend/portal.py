"""Asosiy backend: XDG RemoteDesktop portal (GNOME Wayland'ning rasmiy yo'li), jeepney orqali.

Birinchi ishga tushishda GNOME "masofadan boshqarish" ruxsatini so'raydi. Ruxsat tokeni
(restore_token) faylga 0600 huquq bilan saqlanadi, keyingi safar dialog chiqmaydi.

Eslatma: libei (python-libei) ham shu portal orqali ishlaydi, lekin uning Python bog'lamasi
hali juda yangi. Bu yerda portalning o'z Notify* metodlari ishlatiladi: qo'shimcha C kutubxona
kerak emas va bu yo'l shu kompyuterda tekshirilgan.
"""
import json
import os
import time
from pathlib import Path

from .base import InputBackend
from .keymap import BUTTONS, KEYS

_BUS = "org.freedesktop.portal.Desktop"
_PATH = "/org/freedesktop/portal/desktop"
_RD = "org.freedesktop.portal.RemoteDesktop"
_REQ = "org.freedesktop.portal.Request"
_SESSION = "org.freedesktop.portal.Session"

DEVICE_KEYBOARD, DEVICE_POINTER = 1, 2
DEVICE_TYPES = DEVICE_KEYBOARD | DEVICE_POINTER


class PortalBackend(InputBackend):
    name = "portal"

    def __init__(self, token_file="~/.local/state/jarvis/portal.token", log=print, timeout=180):
        super().__init__(log)
        self.token_file = Path(os.path.expanduser(token_file))
        self.timeout = timeout
        self._conn = None
        self._session = None
        self._sender = ""
        self._n = 0

    # ---------------- D-Bus yordamchilari ----------------
    def _token(self):
        self._n += 1
        return f"jarvis{int(time.time() * 1000)}x{self._n}"

    @staticmethod
    def _addr():
        from jeepney import DBusAddress
        return DBusAddress(_PATH, bus_name=_BUS, interface=_RD)

    @staticmethod
    def _check(reply):
        from jeepney import MessageType
        if reply.header.message_type == MessageType.error:
            raise RuntimeError(f"D-Bus xatosi: {reply.header.fields.get(4, '')} {reply.body}")
        return reply

    def _call(self, member, signature, body, token):
        """Portal metodini chaqirib, Request.Response signalini kutadi."""
        from jeepney import MatchRule, message_bus, new_method_call
        from jeepney.io.blocking import Proxy

        path = f"/org/freedesktop/portal/desktop/request/{self._sender}/{token}"
        rule = MatchRule(type="signal", interface=_REQ, member="Response", path=path)
        Proxy(message_bus, self._conn).AddMatch(rule)
        with self._conn.filter(rule) as queue:
            self._check(self._conn.send_and_get_reply(new_method_call(self._addr(), member, signature, body)))
            msg = self._conn.recv_until_filtered(queue, timeout=self.timeout)
        code, results = msg.body
        if code == 1:
            raise RuntimeError("foydalanuvchi ruxsat bermadi")
        if code != 0:
            raise RuntimeError(f"portal xatosi (kod {code})")
        return results

    def _notify(self, member, signature, *args):
        from jeepney import new_method_call
        self._check(self._conn.send_and_get_reply(
            new_method_call(self._addr(), member, signature, (self._session, {}) + args)))

    # ---------------- ulanish ----------------
    def create_and_select(self):
        """Seans yaratadi va qurilmalarni tanlaydi (ruxsat dialogi hali chiqmaydi)."""
        from jeepney.io.blocking import open_dbus_connection
        self._conn = open_dbus_connection(bus="SESSION")
        self._sender = self._conn.unique_name[1:].replace(".", "_")

        t = self._token()
        res = self._call("CreateSession", "a{sv}",
                         ({"handle_token": ("s", t), "session_handle_token": ("s", t + "s")},), t)
        self._session = res["session_handle"][1]

        t = self._token()
        opts = {"handle_token": ("s", t), "types": ("u", DEVICE_TYPES), "persist_mode": ("u", 2)}
        saved = self._load_token()
        if saved:
            opts["restore_token"] = ("s", saved)
        self._call("SelectDevices", "oa{sv}", (self._session, opts), t)

    def _start(self):
        self.create_and_select()
        t = self._token()
        res = self._call("Start", "osa{sv}", (self._session, "", {"handle_token": ("s", t)}), t)
        devices = res.get("devices", ("u", DEVICE_TYPES))[1]
        if not devices & DEVICE_KEYBOARD:
            raise RuntimeError("klaviatura ruxsati berilmadi")
        if not devices & DEVICE_POINTER:
            self.log("Ogohlantirish: sichqoncha ruxsati berilmadi (kursor/skroll ishlamaydi)")
        token = res.get("restore_token")
        if token:
            self._save_token(token[1])

    def _close(self):
        if self._conn is not None and self._session:
            try:
                from jeepney import DBusAddress, new_method_call
                self._conn.send_and_get_reply(
                    new_method_call(DBusAddress(self._session, bus_name=_BUS, interface=_SESSION), "Close"))
            except Exception:
                pass
        if self._conn is not None:
            self._conn.close()
        self._conn = self._session = None

    # ---------------- kiritish ----------------
    def _key(self, name, down):
        self._notify("NotifyKeyboardKeysym", "oa{sv}iu", KEYS[name].keysym, 1 if down else 0)

    def _button(self, name, down):
        self._notify("NotifyPointerButton", "oa{sv}iu", BUTTONS[name], 1 if down else 0)

    def _motion(self, dx, dy):
        self._notify("NotifyPointerMotion", "oa{sv}dd", dx, dy)

    def _scroll(self, steps):
        self._notify("NotifyPointerAxisDiscrete", "oa{sv}ui", 0, steps)   # 0 = vertikal o'q

    # ---------------- ruxsat tokeni ----------------
    def _load_token(self):
        try:
            d = json.loads(self.token_file.read_text())
            return d.get("restore_token") if d.get("types") == DEVICE_TYPES else None
        except (OSError, ValueError):
            return None

    def _save_token(self, token):
        try:
            self.token_file.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
            fd = os.open(self.token_file, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
            with os.fdopen(fd, "w") as f:
                json.dump({"restore_token": token, "types": DEVICE_TYPES}, f)
            os.chmod(self.token_file, 0o600)
        except OSError as e:
            self.log(f"Ruxsat tokenini saqlab bo'lmadi: {e}")
