"""To'liq sikl simulyatsiyasi: sintetik qo'llar -> kuzatuv/filtr -> holat mashinasi -> amallar."""
import unittest

from helpers import Sim, make_hand


def moving(pose, dx=0.0, dy=0.0, **kw):
    return lambda k: [make_hand(pose, shift=(dx * k, dy * k), **kw)]


class ModeTests(unittest.TestCase):
    def test_volume_up_and_down(self):
        s = Sim()
        s.hold(10, make_hand("point"))
        self.assertEqual(s.mode, "VOLUME")
        s.path(30, moving("point", dy=-0.4))           # qo'l yuqoriga
        self.assertGreater(s.actions.total("volume"), 0)
        s2 = Sim()
        s2.hold(10, make_hand("point"))
        s2.path(30, moving("point", dy=0.4))
        self.assertLess(s2.actions.total("volume"), 0)

    def test_scroll_natural_direction(self):
        s = Sim()
        s.hold(10, make_hand("two"))
        self.assertEqual(s.mode, "SCROLL")
        s.path(20, moving("two", dy=0.3))               # qo'l pastga -> natural: g'ildirak yuqoriga (manfiy)
        self.assertLess(s.actions.total("scroll"), 0)

    def test_scroll_ignores_jitter(self):
        s = Sim()
        s.hold(10, make_hand("two"))
        for i in range(90):
            s.step(make_hand("two", shift=(0, 0.002 * (-1) ** i)))
        self.assertEqual(s.actions.count("scroll"), 0)

    def test_fist_stops_mode_immediately(self):
        s = Sim()
        s.hold(10, make_hand("two"))
        s.hold(4, make_hand("fist"))
        self.assertEqual(s.mode, "IDLE")

    def test_short_flicker_keeps_mode(self):
        s = Sim()
        s.hold(10, make_hand("two"))
        s.hold(2, make_hand("three"))                   # 2 kadr noto'g'ri poza
        s.hold(5, make_hand("two"))
        self.assertEqual(s.mode, "SCROLL")
        self.assertTrue(all("SWIPE" not in line for line in s.log))

    def test_direct_switch_between_modes_is_fast(self):
        s = Sim()
        s.hold(10, make_hand("two"))
        self.assertEqual(s.mode, "SCROLL")
        for i in range(30):
            s.step(make_hand("cursor"))
            if s.mode == "CURSOR":
                break
        self.assertLessEqual(i + 1, 7)            # ~0.2 s ichida (0.3 s chiqish kutilmaydi)

    def test_switch_mode_not_interrupted_by_brief_other_pose(self):
        # SWITCH (harakatli) rejimida boshqa poza 0.2 s ko'rinsa ham tanlash uzilmaydi
        s = Sim()
        s.hold(15, make_hand("palm"))
        s.hold(6, make_hand("two"))
        s.hold(5, make_hand("palm"))
        self.assertEqual(s.mode, "SWITCH")

    def test_pose_change_switches_mode(self):
        s = Sim()
        s.hold(10, make_hand("two"))
        s.hold(30, make_hand("three"))
        self.assertEqual(s.mode, "SWIPE")

    def test_swipes_four_directions(self):
        for (dx, dy), name in {(0.5, 0): "right", (-0.5, 0): "left", (0, -0.5): "up", (0, 0.5): "down"}.items():
            s = Sim()
            s.hold(10, make_hand("three"))
            s.path(8, moving("three", dx, dy))
            s.hold(10, make_hand("three", shift=(dx, dy)))
            self.assertEqual([c[1] for c in s.actions.calls if c[0] == "swipe"], [name], name)

    def test_slow_drift_is_not_swipe(self):
        s = Sim()
        s.hold(10, make_hand("three"))
        s.path(120, moving("three", dx=0.5))           # 4 soniyada sekin
        self.assertEqual(s.actions.count("swipe"), 0)

    def test_hand_lost_releases_everything(self):
        s = Sim()
        s.hold(10, make_hand("two"))
        s.empty(12)                                     # 0.4 s
        self.assertEqual(s.mode, "IDLE")
        self.assertIn("release_all", s.actions.names())

    def test_one_hand_in_view_while_other_resting(self):
        # ikkinchi qo'l musht holida turibdi: bir qo'lli boshqaruv ishlashi kerak
        s = Sim()
        rest = make_hand("fist", shift=(0.6, 0.1), scale=0.8)
        s.hold(10, make_hand("two"), rest)
        self.assertEqual(s.mode, "SCROLL")


class SwitchTests(unittest.TestCase):
    """✋ ochiq kaft: masofaga asoslangan oyna tanlash."""

    def enter(self):
        s = Sim()
        s.hold(15, make_hand("palm"))
        self.assertEqual(s.mode, "SWITCH")
        return s

    def steps(self, s):
        return [c[1] for c in s.actions.calls if c[0] == "window_step"]

    def test_slow_move_right_selects_windows_then_fist_opens(self):
        s = self.enter()
        s.path(90, moving("palm", dx=0.6))              # 3 soniyada sekin (siltash emas)
        self.assertGreaterEqual(len(self.steps(s)), 2)
        self.assertTrue(all(self.steps(s)))             # hammasi "keyingi"
        self.assertNotIn("window_release", s.actions.names())   # hali tanlash davom etyapti
        s.hold(5, make_hand("fist", shift=(0.6, 0)))
        self.assertEqual(s.actions.count("window_release"), 1)
        self.assertEqual(s.mode, "IDLE")

    def test_move_left_is_previous(self):
        s = self.enter()
        s.path(40, moving("palm", dx=-0.4))
        self.assertTrue(self.steps(s))
        self.assertFalse(any(self.steps(s)))

    def test_back_and_forth(self):
        s = self.enter()
        s.path(30, moving("palm", dx=0.4))
        # qaytishda boshlang'ich joydan sal o'tib ketamiz (bitta qadam ~0.9 kaft)
        s.path(30, lambda k: [make_hand("palm", shift=(0.4 - 0.55 * k, 0))])
        st = self.steps(s)
        self.assertIn(True, st)
        self.assertIn(False, st)

    def test_up_opens_overview_and_no_window_steps(self):
        s = self.enter()
        s.path(30, moving("palm", dy=-0.5))
        self.assertEqual([c for c in s.actions.calls if c[0] == "overview"], [("overview", True)])
        self.assertEqual(self.steps(s), [])
        s2 = self.enter()
        s2.path(30, moving("palm", dy=0.5))
        self.assertIn(("overview", False), s2.actions.calls)

    def test_up_then_down_in_same_hold(self):
        # bitta ushlashda: yuqoriga = ochish, so'ng pastga = yopish, yana yuqoriga = ochish
        s = self.enter()
        s.path(20, moving("palm", dy=-0.5))
        s.hold(15, make_hand("palm", shift=(0, -0.5)))
        s.path(20, lambda k: [make_hand("palm", shift=(0, -0.5 + 0.5 * k))])
        s.hold(15, make_hand("palm"))
        s.path(20, moving("palm", dy=-0.5))
        ov = [c[1] for c in s.actions.calls if c[0] == "overview"]
        self.assertEqual(ov, [True, False, True])
        self.assertEqual(self.steps(s), [])

    def test_repeated_open_close_over_many_holds(self):
        s = self.enter()
        for _ in range(3):
            s.path(20, moving("palm", dy=-0.5))
            s.hold(15, make_hand("palm", shift=(0, -0.5)))
            s.path(20, lambda k: [make_hand("palm", shift=(0, -0.5 + 0.5 * k))])
            s.hold(15, make_hand("palm"))
            s.hold(6, make_hand("fist"))
            s.hold(15, make_hand("palm"))
        ov = [c[1] for c in s.actions.calls if c[0] == "overview"]
        self.assertEqual(ov, [True, False] * 3)

    def test_still_palm_does_nothing(self):
        s = self.enter()
        for i in range(90):
            s.step(make_hand("palm", shift=(0.004 * (-1) ** i, 0)))
        s.hold(5, make_hand("fist"))
        self.assertEqual(self.steps(s), [])
        self.assertNotIn("window_release", s.actions.names())   # Alt hech bosilmagan

    def test_hand_lost_releases_alt(self):
        s = self.enter()
        s.path(30, moving("palm", dx=0.4))
        s.empty(12)
        self.assertIn("window_release", s.actions.names())
        self.assertIn("release_all", s.actions.names())

    def test_short_palm_flash_does_not_enter(self):
        s = Sim()
        s.hold(6, make_hand("palm"))                    # 0.2 s
        s.hold(10, make_hand("fist"))
        self.assertTrue(all("SWITCH" not in line for line in s.log))

    def test_can_disable_switch_and_swipe(self):
        s = Sim()
        s.cfg["switch"]["enabled"] = False
        s.cfg["swipe"]["enabled"] = False
        s.hold(20, make_hand("palm"))
        s.hold(20, make_hand("three"))
        self.assertEqual(s.mode, "IDLE")


class CursorTests(unittest.TestCase):
    def enter(self):
        s = Sim()
        s.hold(10, make_hand("cursor"))
        self.assertEqual(s.mode, "CURSOR")
        return s

    def test_cursor_moves(self):
        s = self.enter()
        s.path(20, moving("cursor", dx=0.2))
        moves = [c for c in s.actions.calls if c[0] == "pointer_move"]
        self.assertTrue(moves)
        self.assertGreater(sum(c[1] for c in moves), 0)   # o'ngga

    def test_short_pinch_is_click(self):
        s = self.enter()
        s.hold(5, make_hand("cursor", pinch=True))
        s.hold(10, make_hand("cursor"))
        self.assertEqual([c for c in s.actions.calls if c[0] in ("click", "button")], [("click", "left")])

    def test_long_pinch_is_drag(self):
        s = self.enter()
        s.hold(25, make_hand("cursor", pinch=True))        # 0.8 s
        s.path(10, moving("cursor", dx=0.1, pinch=True))
        s.hold(10, make_hand("cursor", shift=(0.1, 0)))
        btn = [c for c in s.actions.calls if c[0] in ("click", "button")]
        self.assertEqual(btn, [("button", "left", True), ("button", "left", False)])

    def test_pinch_keeps_cursor_mode_even_if_pose_changes(self):
        s = self.enter()
        # pinch paytida ko'rsatkich egilib, poza boshqa narsaga o'xshab ketsa ham rejimdan chiqmaydi
        s.hold(25, make_hand("fist", bent_pinch=True))
        self.assertEqual(s.mode, "CURSOR")
        self.assertEqual(s.actions.count("play_pause"), 0)

    def test_real_fist_exits_cursor(self):
        s = self.enter()
        s.hold(4, make_hand("fist"))       # mushtda bosh barmoq ko'rsatkichga tegadi, lekin bu pinch emas
        self.assertEqual(s.mode, "IDLE")
        self.assertEqual(s.actions.count("click"), 0)

    def test_middle_pinch_is_right_click(self):
        s = self.enter()
        s.hold(5, make_hand("cursor", pinch_middle=True))
        s.hold(10, make_hand("cursor"))
        self.assertIn(("click", "right"), s.actions.calls)

    def test_folding_thumb_to_point_is_not_right_click(self):
        # L -> ☝️: bosh barmoq yig'ilgan o'rta barmoq uchiga tegadi, bu o'ng klik emas
        s = self.enter()
        s.hold(30, make_hand("point"))
        self.assertEqual(s.mode, "VOLUME")
        self.assertNotIn(("click", "right"), s.actions.calls)

    def test_lost_during_drag_releases_button(self):
        s = self.enter()
        s.hold(25, make_hand("cursor", pinch=True))
        s.empty(12)
        self.assertIn(("button", "left", False), s.actions.calls)
        self.assertIn("release_all", s.actions.names())

    def test_cursor_can_be_disabled(self):
        s = Sim()
        s.cfg["cursor"]["enabled"] = False
        s.hold(20, make_hand("cursor"))
        self.assertEqual(s.mode, "IDLE")


class StaticTests(unittest.TestCase):
    def test_thumb_up_plays_once_per_hold(self):
        s = Sim()
        s.hold(60, make_hand("thumb_up"))
        self.assertEqual(s.actions.count("play_pause"), 1)

    def test_thumb_up_needs_hold(self):
        s = Sim()
        s.hold(8, make_hand("thumb_up"))                # ~0.27 s
        s.hold(10, make_hand("fist"))
        self.assertEqual(s.actions.count("play_pause"), 0)

    def test_cooldown(self):
        s = Sim()
        s.hold(20, make_hand("thumb_up"))
        s.hold(3, make_hand("fist"))
        s.hold(20, make_hand("thumb_up"))               # cooldown (1.3 s) tugamagan
        self.assertEqual(s.actions.count("play_pause"), 1)
        s.hold(20, make_hand("fist"))
        s.hold(20, make_hand("thumb_up"))
        self.assertEqual(s.actions.count("play_pause"), 2)

    def test_shaka_opens_telegram(self):
        s = Sim()
        s.hold(30, make_hand("shaka"))
        self.assertEqual(s.actions.count("open_telegram"), 1)


class TwoHandTests(unittest.TestCase):
    L, R = (-0.25, 0.0), (0.25, 0.0)

    def test_sleep_and_wake(self):
        s = Sim()
        s.hold(30, make_hand("palm", shift=self.L, scale=0.8), make_hand("palm", shift=self.R, scale=0.8))
        self.assertEqual(s.mode, "SLEEP")
        s.hold(30, make_hand("point"))                  # uxlashda hech narsa ishlamaydi
        s.hold(30, make_hand("thumb_up"))
        self.assertEqual(s.actions.count("volume") + s.actions.count("play_pause"), 0)
        self.assertEqual(s.mode, "SLEEP")
        s.hold(30, make_hand("palm", shift=self.L, scale=0.8), make_hand("palm", shift=self.R, scale=0.8))
        self.assertEqual(s.mode, "IDLE")

    def test_two_fists_mute(self):
        s = Sim()
        s.hold(30, make_hand("fist", shift=self.L, scale=0.8), make_hand("fist", shift=self.R, scale=0.8))
        self.assertEqual(s.actions.count("mute_toggle"), 1)

    def test_two_hand_pinch_zoom(self):
        s = Sim()

        def hands(k, spread):
            d = 0.15 + spread * k
            return [make_hand("cursor", shift=(-d, 0), scale=0.7, pinch=True),
                    make_hand("cursor", shift=(d, 0), scale=0.7, pinch=True, mirror=True)]
        s.hold(10, *hands(0, 0))
        self.assertEqual(s.mode, "ZOOM")
        s.path(30, lambda k: hands(k, 0.25))            # uzoqlashtirish
        zin = s.actions.total("zoom")
        self.assertGreater(zin, 0)
        s.path(30, lambda k: hands(1 - k, 0.25))        # yaqinlashtirish
        self.assertLess(s.actions.total("zoom"), zin)
        self.assertEqual(s.actions.count("click"), 0)   # zoom paytida tasodifiy klik yo'q

    def test_zoom_ends_when_one_hand_released(self):
        s = Sim()
        a = make_hand("cursor", shift=(-0.15, 0), scale=0.7, pinch=True)
        b = make_hand("cursor", shift=(0.15, 0), scale=0.7, pinch=True, mirror=True)
        s.hold(10, a, b)
        b_open = make_hand("cursor", shift=(0.15, 0), scale=0.7, mirror=True)
        s.hold(15, a, b_open)
        self.assertNotEqual(s.mode, "ZOOM")


if __name__ == "__main__":
    unittest.main()
