"""net1407: список этапов кадра на панели инструментов (sdk/stages_menu.py).

    python -m unittest discover -s tests -t .        (из каталога sdk-python)
"""

from __future__ import annotations

import os
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

try:
    from PyQt6.QtWidgets import QApplication

    from sdk import i18n, stages_menu
except Exception as error:   # нет PyQt6
    raise unittest.SkipTest(f"PyQt6 недоступен: {error}")

# Строки xrsdk_console_list: имя, вид, значение, справка.
ROWS = [
    ("r__step", "action", "", ""),
    ("r_stage_rp_hud_ui", "mask", "on", ""),
    ("r_stage_rp_sun", "mask", "off", ""),
    ("r_stage_cb_ssr", "mask", "on", ""),
    ("r_stage_brand_new", "integer", "1", ""),
    ("r_stage_", "mask", "on", ""),               # пустое имя этапа - не этап
    ("r_stage_rp_sun", "mask", "on", ""),          # повтор - берётся первое
    ("r4_light_only", "mask", "off", ""),
    ("jump_to_level", "action", "", ""),
]


class FakeEngine:
    def __init__(self, rows) -> None:
        self.rows, self.sent = rows, []

    def console_list(self):
        if isinstance(self.rows, Exception):
            raise self.rows
        return list(self.rows)

    def console(self, command: str) -> bool:
        self.sent.append(command)
        return True


class Rows(unittest.TestCase):
    def test_values_of_flags_and_numbers(self) -> None:
        for value, expected in (("on", True), ("off", False), ("1", True), ("0", False), ("0.000", False),
                                ("2.5", True), ("", False), ("ON ", True), ("nonsense", False)):
            with self.subTest(value=value):
                self.assertEqual(stages_menu.is_on(value), expected)

    def test_alphabetical_engine_list_is_put_in_frame_order(self) -> None:
        # Движок отдаёт команды по алфавиту: cb_* раньше rp_*, внутри - тоже по буквам.
        names = ["r_stage_" + s for s in sorted(stages_menu.STAGE_LABELS)] + ["r_stage_zz_new", "r_stage_aa_new"]
        got = [row[1] for row in stages_menu.stage_rows([(n, "mask", "on", "") for n in sorted(names)])]
        self.assertEqual(got, list(stages_menu.STAGE_LABELS) + ["aa_new", "zz_new"])
        self.assertLess(got.index("rp_sun"), got.index("rp_lights"))       # фазы кадра - как идут в кадре
        self.assertLess(got.index("rp_lights"), got.index("cb_probe"))     # сведение - после фаз

    def test_stages_come_from_the_engine(self) -> None:
        self.assertEqual(stages_menu.stage_rows(ROWS), [
            ("r_stage_rp_hud_ui", "rp_hud_ui", True),
            ("r_stage_rp_sun", "rp_sun", False),
            ("r_stage_cb_ssr", "cb_ssr", True),
            ("r_stage_brand_new", "brand_new", True),      # этап, о котором SDK не знает
        ])
        self.assertEqual(stages_menu.stage_rows([]), [])
        self.assertEqual(stages_menu.stage_rows(None), [])

    def test_view_modes_only_if_the_build_has_them(self) -> None:
        views = stages_menu.view_rows(ROWS)
        self.assertEqual([(v[0], v[3]) for v in views], [("r4_light_only", False)])   # r4_wireframe в сборке нет
        both = stages_menu.view_rows(ROWS + [("r4_wireframe", "mask", "on", "")])
        self.assertEqual([(v[0], v[3]) for v in both], [("r4_light_only", False), ("r4_wireframe", True)])

    def test_every_known_stage_has_a_translated_label(self) -> None:
        i18n.set_language("ru")
        self.addCleanup(i18n.set_language, "en")
        for stage, label in stages_menu.STAGE_LABELS.items():
            with self.subTest(stage=stage):
                self.assertIn(label, i18n._RU)
                self.assertTrue(stages_menu.stage_title(stage).endswith(f"({stage})"))
        self.assertEqual(stages_menu.stage_title("brand_new"), "brand_new")


class FrameView(unittest.TestCase):
    def test_current_buffer_comes_from_r_view(self) -> None:
        self.assertIsNone(stages_menu.frame_view(ROWS))                       # движок без r_view
        self.assertEqual(stages_menu.frame_view(ROWS + [("r_view", "integer", "3", "")]), 3)
        self.assertEqual(stages_menu.frame_view([("r_view", "integer", "0", "")]), 0)
        self.assertEqual(stages_menu.frame_view([("r_view", "integer", "42", "")]), 0)    # незнакомый номер
        self.assertEqual(stages_menu.frame_view([("r_view", "integer", "", "")]), 0)

    def test_views_are_numbered_like_the_engine(self) -> None:
        self.assertEqual([n for n, _ in stages_menu.FRAME_VIEWS], list(range(7)))
        for _number, label in stages_menu.FRAME_VIEWS:
            self.assertIn(label, i18n._RU)


class Button(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        if sys.platform.startswith("linux") and not (os.environ.get("DISPLAY") or os.environ.get("WAYLAND_DISPLAY")):
            raise unittest.SkipTest("нет дисплея")
        cls.app = QApplication.instance() or QApplication(sys.argv[:1])

    def make(self, rows):
        engine = FakeEngine(rows)
        button = stages_menu.FrameStagesButton(engine)
        self.addCleanup(button.deleteLater)
        button.rebuild()
        return engine, button

    @staticmethod
    def checkable(button):
        return [a for a in button.menu().actions() if a.isCheckable()]

    def test_menu_shows_stages_with_their_state_and_sends_commands(self) -> None:
        engine, button = self.make(ROWS)
        actions = self.checkable(button)
        self.assertEqual([a.isChecked() for a in actions], [True, False, True, True, False])
        self.assertIn("(rp_sun)", actions[1].text())
        self.assertEqual(engine.sent, [], "показ меню ничего не меняет в движке")

        actions[0].setChecked(False)          # выключили этап
        actions[1].setChecked(True)           # включили обратно другой
        actions[4].setChecked(True)           # «Только свет»
        self.assertEqual(engine.sent, ["r_stage_rp_hud_ui 0", "r_stage_rp_sun 1", "r4_light_only 1"])
        self.assertIn("−1", button.text())    # на кнопке видно: один этап выключен
        self.assertIn("+1", button.text())    # и один отладочный вид включён

    def test_switch_all_on_touches_only_disabled_stages(self) -> None:
        engine, button = self.make(ROWS)
        self.checkable(button)[0].setChecked(False)
        engine.sent.clear()
        button._all_on()
        self.assertEqual(sorted(engine.sent), ["r_stage_rp_hud_ui 1", "r_stage_rp_sun 1"])
        self.assertNotIn("−", button.text())
        self.assertFalse(self.checkable(button)[4].isChecked(), "отладочный вид «включить все» не трогает")

    def test_menu_opens_without_an_engine(self) -> None:
        for rows in ([], RuntimeError("engine is dead")):
            with self.subTest(rows=rows):
                engine, button = self.make(rows)
                actions = button.menu().actions()
                self.assertEqual(len(actions), 1)
                self.assertFalse(actions[0].isEnabled())
        engine, button = self.make([("jump_to_level", "action", "", "")])     # движок без r_stage_*
        self.assertFalse(button.menu().actions()[0].isEnabled())
        self.assertEqual(self.checkable(button), [])

    def test_frame_view_is_one_choice_and_shows_on_the_button(self) -> None:
        engine, button = self.make(ROWS + [("r_view", "integer", "0", "")])
        frame = button._frame_actions
        self.assertEqual(len(frame), 7)
        self.assertEqual([a.isChecked() for a in frame], [True] + [False] * 6)
        self.assertEqual(len(self.checkable(button)), 7 + 5)     # буферы, этапы и «Только свет»

        frame[1].trigger()                       # альбедо
        self.assertEqual(engine.sent, ["r_view 1"])
        self.assertEqual([a.isChecked() for a in frame], [False, True] + [False] * 5, "выбран ровно один")
        self.assertIn("Albedo", button.text())
        frame[1].trigger()                       # тот же ещё раз - движку ничего не шлём
        self.assertEqual(engine.sent, ["r_view 1"])
        frame[0].trigger()                       # обратно к кадру
        self.assertEqual(engine.sent, ["r_view 1", "r_view 0"])
        self.assertNotIn("Albedo", button.text())

    def test_no_frame_views_without_r_view_in_the_engine(self) -> None:
        engine, button = self.make(ROWS)
        self.assertEqual(button._frame_actions, [])
        engine, button = self.make([("r_view", "integer", "5", "")])      # только разбор кадра, этапов нет
        self.assertEqual(len(button._frame_actions), 7)
        self.assertTrue(button._frame_actions[5].isChecked())
        self.assertIn("Lighting", button.text())

    def test_new_engine_resets_the_marks_on_the_button(self) -> None:
        engine, button = self.make(ROWS)
        self.checkable(button)[0].setChecked(False)
        self.assertIn("−2", button.text())    # один выключили сами, один был выключен в движке
        button.set_engine(FakeEngine(ROWS))   # движок перезапущен: этапы в нём снова включены
        self.assertNotIn("−", button.text())


if __name__ == "__main__":
    unittest.main()
