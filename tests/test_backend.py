"""Kiritish qatlami, tizim amallari va sozlamalar (haqiqiy tugma bosilmaydi, buyruq ishga tushmaydi)."""
import os
import tempfile
import unittest

import helpers  # noqa: F401  (sys.path)

from config import DEFAULTS, load_config
from input_backend import ChainBackend, InputBackend, SystemActions, UInputBackend
from input_backend import system_actions as sa
from input_backend.keymap import BUTTONS, KEYS


class FakeBackend(InputBackend):
    name = "fake"

    def __init__(self, fail=False):
        super().__init__(log=lambda *_: None)
        self.fail = fail
        self.events = []

    def _start(self):
        if self.fail:
            raise RuntimeError("yo'q")

    def _key(self, name, down):
        self.events.append(("key", name, down))

    def _button(self, name, down):
        self.events.append(("btn", name, down))

    def _motion(self, dx, dy):
        self.events.append(("move", dx, dy))

    def _scroll(self, steps):
        self.events.append(("scroll", steps))


def ready(fail=False):
    b = FakeBackend(fail)
    b.start()
    return b


class BackendTests(unittest.TestCase):
    def test_not_ready_does_nothing(self):
        b = FakeBackend()
        self.assertFalse(b.combo("Alt", "Tab"))
        self.assertFalse(b.scroll(3))
        self.assertEqual(b.events, [])

    def test_combo_order(self):
        b = ready()
        b.combo("Alt", "Shift", "Tab", gap=0)
        self.assertEqual([e[1:] for e in b.events],
                         [("Alt", True), ("Shift", True), ("Tab", True),
                          ("Tab", False), ("Shift", False), ("Alt", False)])

    def test_release_all(self):
        b = ready()
        b.key_down("Ctrl")
        b.button_down("left")
        b.release_all()
        self.assertIn(("btn", "left", False), b.events)
        self.assertIn(("key", "Ctrl", False), b.events)
        b.events.clear()
        b.release_all()                       # ikkinchi marta: hech narsa qolmagan
        self.assertEqual(b.events, [])

    def test_unknown_key(self):
        with self.assertRaises(KeyError):
            ready().key_down("Hyper")

    def test_scroll_zero_ignored(self):
        b = ready()
        self.assertFalse(b.scroll(0))
        self.assertEqual(b.events, [])

    def test_chain_falls_back(self):
        a, c = FakeBackend(fail=True), FakeBackend()
        chain = ChainBackend([a, c], log=lambda *_: None)
        self.assertTrue(chain.start())
        chain.combo("Super", gap=0)
        self.assertEqual(c.events, [("key", "Super", True), ("key", "Super", False)])
        self.assertEqual(a.events, [])

    def test_chain_all_fail(self):
        chain = ChainBackend([FakeBackend(True), FakeBackend(True)], log=lambda *_: None)
        self.assertFalse(chain.start())
        self.assertEqual(chain.state, "failed")

    def test_uinput_without_permission_fails_cleanly(self):
        b = UInputBackend(log=lambda *_: None)
        if os.access("/dev/uinput", os.W_OK):
            self.skipTest("/dev/uinput ga ruxsat bor")
        self.assertFalse(b.start())
        self.assertIn("uinput", b.error)

    def test_keymap_complete(self):
        for name, k in KEYS.items():
            self.assertGreater(k.keysym, 0, name)
            self.assertGreater(k.evdev, 0, name)
        self.assertEqual(BUTTONS["left"], 0x110)


class ActionsTests(unittest.TestCase):
    def setUp(self):
        self.cmds = []
        self._orig = sa._run
        sa._run = lambda cmd, timeout=3: (self.cmds.append(cmd) or (True, ""))
        self.cfg = load_config(None)
        self.cfg["notify"] = False
        self.b = ready()
        self.a = SystemActions(self.b, self.cfg, log=lambda *_: None)

    def tearDown(self):
        sa._run = self._orig

    def keys(self):
        return [e for e in self.b.events if e[0] == "key" and e[2]]

    def test_volume_commands(self):
        self.a.volume(2)
        self.a.volume(-1)
        self.assertIn(["wpctl", "set-volume", "-l", "1.0", "@DEFAULT_AUDIO_SINK@", "10%+"], self.cmds)
        self.assertIn(["wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", "5%-"], self.cmds)

    def test_mute(self):
        self.a.mute_toggle()
        self.assertEqual(self.cmds, [["wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "toggle"]])

    def test_swipe_window_and_workspace(self):
        self.a.swipe("right")
        self.assertEqual([e[1] for e in self.keys()], ["Alt", "Tab"])
        self.b.events.clear()
        self.cfg["swipe"]["right"] = "workspace_right"
        self.a.swipe("right")
        self.assertEqual([e[1] for e in self.keys()], ["Ctrl", "Alt", "Right"])

    def test_overview_open_close_logic(self):
        self.a.swipe("down")                     # ochilmagan: hech narsa
        self.assertEqual(self.keys(), [])
        self.a.swipe("up")
        self.a.swipe("up")                       # ikkinchi marta ochmaydi
        self.assertEqual(len(self.keys()), 1)
        self.a.swipe("down")
        self.assertEqual([e[1] for e in self.keys()], ["Super", "Super"])

    def _gnome_says(self, active):
        out = f"(<{'true' if active else 'false'}>,)"
        sa._run = lambda cmd, timeout=3: (self.cmds.append(cmd) or (True, out if cmd[0] == "gdbus" else ""))

    def test_overview_uses_real_gnome_state(self):
        # overview boshqa yo'l bilan yopilgan (Esc/sichqoncha): eslab qolingan holat "ochiq" bo'lsa ham
        self.a._overview_open = True
        self._gnome_says(False)
        self.a.overview(True)
        self.assertEqual([e[1] for e in self.keys()], ["Super"])          # baribir ochadi
        self.assertNotIn("allaqachon", self.a.last_message)

    def test_overview_already_open_in_gnome(self):
        self._gnome_says(True)
        self.a.overview(True)
        self.assertEqual(self.keys(), [])                                 # qayta bosmaydi (yopib qo'ymaydi)
        self.a.overview(False)
        self.assertEqual([e[1] for e in self.keys()], ["Super"])          # yopadi

    def test_overview_close_when_already_closed(self):
        self._gnome_says(False)
        self.a.overview(False)
        self.assertEqual(self.keys(), [])

    def test_window_switcher_holds_alt(self):
        self.a.window_step(True)
        self.a.window_step(True)
        self.a.window_step(False)
        self.assertTrue(self.b.is_down("Alt"))          # tanlash davomida Alt ushlab turiladi
        alt_downs = [e for e in self.b.events if e == ("key", "Alt", True)]
        self.assertEqual(len(alt_downs), 1)
        self.assertEqual([e[1] for e in self.keys()].count("Tab"), 3)
        self.assertEqual([e[1] for e in self.keys()].count("Shift"), 1)
        self.a.window_release()
        self.assertFalse(self.b.is_down("Alt"))
        self.assertEqual(self.b.events[-1], ("key", "Alt", False))

    def test_window_release_without_alt_does_nothing(self):
        self.a.window_release()
        self.assertEqual(self.b.events, [])

    def test_zoom_ctrl_scroll(self):
        self.a.zoom(2)
        self.assertEqual(self.b.events, [("key", "Ctrl", True), ("scroll", -2), ("key", "Ctrl", False)])

    def test_zoom_ctrl_keys(self):
        self.cfg["zoom"]["method"] = "ctrl_keys"
        self.a.zoom(-1)
        self.assertEqual([e[1] for e in self.keys()], ["Ctrl", "minus"])

    def test_dry_run_touches_nothing(self):
        a = SystemActions(self.b, self.cfg, log=lambda *_: None, dry_run=True)
        for fn, args in (("volume", (1,)), ("swipe", ("up",)), ("zoom", (1,)), ("click", ("left",)),
                         ("scroll", (2,)), ("mute_toggle", ()), ("play_pause", ()), ("open_telegram", ())):
            getattr(a, fn)(*args)
        self.assertEqual(self.b.events, [])
        self.assertEqual(self.cmds, [])

    def test_not_ready_backend_is_started_not_used(self):
        b = FakeBackend()
        a = SystemActions(b, self.cfg, log=lambda *_: None)
        a.swipe("right")
        self.assertIn(b.state, ("connecting", "ready"))
        self.assertEqual(b.events, [])


class ConfigTests(unittest.TestCase):
    def test_defaults(self):
        cfg = load_config(None)
        self.assertEqual(cfg["model"]["num_hands"], 2)
        self.assertIsNot(cfg["timing"], DEFAULTS["timing"])      # nusxa, asl qiymatlar o'zgarmaydi

    def _write(self, text):
        f = tempfile.NamedTemporaryFile("w", suffix=".yaml", delete=False)
        f.write(text)
        f.close()
        self.addCleanup(os.unlink, f.name)
        return f.name

    def test_yaml_partial_override(self):
        try:
            import yaml  # noqa: F401
        except ImportError:
            self.skipTest("PyYAML yo'q")
        cfg = load_config(self._write("scroll:\n  gain: 2.5\n"))
        self.assertEqual(cfg["scroll"]["gain"], 2.5)
        self.assertEqual(cfg["scroll"]["natural"], True)

    def test_yaml_unknown_key_rejected(self):
        try:
            import yaml  # noqa: F401
        except ImportError:
            self.skipTest("PyYAML yo'q")
        with self.assertRaises(KeyError):
            load_config(self._write("scroll:\n  gian: 2.5\n"))

    def test_project_config_yaml_valid(self):
        try:
            import yaml  # noqa: F401
        except ImportError:
            self.skipTest("PyYAML yo'q")
        cfg = load_config(os.path.join(helpers.ROOT, "config.yaml"))
        # YAML'da qo'shtirnoqsiz on/off mantiqiy qiymatga aylanib ketadi: tekshiramiz
        self.assertEqual(cfg["gestures"]["pinch"]["on"], 0.28)
        self.assertEqual(cfg["gestures"]["pinch"]["off"], 0.38)
        self.assertNotIn(True, cfg["gestures"]["pinch"])


if __name__ == "__main__":
    unittest.main()
