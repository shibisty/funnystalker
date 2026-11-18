"""net1406: зоны окна (sdk/zones.py) - раскладка доков, её сохранение в ini и восстановление.

    python -m unittest discover -s tests -t .        (из каталога sdk-python)

Окно - обычный QMainWindow с пустыми панелями: движок не нужен. Без PyQt6 или дисплея тесты пропускаются.
"""

from __future__ import annotations

import os
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

try:
    from PyQt6.QtCore import QSettings, Qt
    from PyQt6.QtWidgets import QApplication, QLabel, QMainWindow

    from sdk import zones
except Exception as error:   # нет PyQt6
    raise unittest.SkipTest(f"PyQt6 недоступен: {error}")

ALL_KEYS = [key for zone in zones.ZONES for key in zones.DEFAULT_LAYOUT[zone]]


class Normalise(unittest.TestCase):
    """Чистая логика: раскладка из ini, которую могли править руками."""

    def test_default_covers_every_panel_once(self) -> None:
        layout = zones.normalise(zones.DEFAULT_LAYOUT, ALL_KEYS)
        self.assertEqual(layout, zones.DEFAULT_LAYOUT)
        self.assertEqual(sorted(k for keys in layout.values() for k in keys), sorted(ALL_KEYS))

    def test_unknown_and_repeated_entries_are_dropped(self) -> None:
        layout = zones.normalise({"left_top": ["Saves", "Nonsense", "Saves"], "bottom": ["Saves", "Console"],
                                  "attic": ["Levels"]}, ALL_KEYS)
        self.assertEqual(layout["left_top"][0], "Saves")
        self.assertEqual(sum(keys.count("Saves") for keys in layout.values()), 1)
        self.assertNotIn("Nonsense", [k for keys in layout.values() for k in keys])
        self.assertIn("Levels", layout["left_bottom"])          # зоны attic нет - панель на месте по умолчанию

    def test_missing_panels_go_to_their_default_zone(self) -> None:
        layout = zones.normalise({"bottom": ["Console"]}, ALL_KEYS + ["Brand new"])
        self.assertEqual(layout["bottom"], ["Console", "Scenario"])
        self.assertIn("Gamedata", layout["left_top"])
        self.assertIn("Brand new", layout[zones.FALLBACK_ZONE])  # панель, о которой раскладка не знает

    def test_dock_names_are_stable_identifiers(self) -> None:
        self.assertEqual(zones.dock_name("Engine frame"), "zone_engine_frame")
        self.assertEqual(len({zones.dock_name(k) for k in ALL_KEYS}), len(ALL_KEYS))


class Window(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        if sys.platform.startswith("linux") and not (os.environ.get("DISPLAY") or os.environ.get("WAYLAND_DISPLAY")):
            raise unittest.SkipTest("нет дисплея")
        cls.app = QApplication.instance() or QApplication(sys.argv[:1])

    def setUp(self) -> None:
        self._dir = tempfile.TemporaryDirectory()
        self.addCleanup(self._dir.cleanup)
        self.ini = str(Path(self._dir.name) / "settings.ini")

    def settings(self) -> QSettings:
        return QSettings(self.ini, QSettings.Format.IniFormat)

    def make(self, settings=None, keys=ALL_KEYS):
        window = QMainWindow()
        window.resize(1400, 900)
        window.setCentralWidget(QLabel("engine"))
        z = zones.Zones(window, settings)
        for key in keys:
            z.add(key, QLabel(key), scroll=key not in ("Console", "Scenario"))
        self.addCleanup(self.dispose, window)
        return window, z

    def dispose(self, window) -> None:
        window.close()
        window.deleteLater()
        self.app.processEvents()

    def shown(self, window) -> None:
        window.show()
        for _ in range(5):
            self.app.processEvents()

    def test_default_layout_puts_every_panel_in_its_zone(self) -> None:
        window, z = self.make()
        z.restore()
        self.shown(window)
        self.assertEqual(z.layout(), zones.DEFAULT_LAYOUT)
        self.assertEqual(z.hidden(), list(zones.DEFAULT_HIDDEN))
        # Вкладки одной зоны - одна группа, первая панель зоны - сверху.
        group = {d.objectName() for d in window.tabifiedDockWidgets(z.dock("Gamedata"))}
        self.assertEqual(group, {zones.dock_name("Spawner"), zones.dock_name("Story")})
        frame = window.rect()
        self.assertTrue(frame.intersects(z.dock("Gamedata").geometry()))
        self.assertFalse(frame.intersects(z.dock("Spawner").geometry()))   # вкладка на заднем плане
        # Левая и правая зоны поделены по высоте: нижняя половина под верхней.
        for side in ("left", "right"):
            top = z.dock(zones.DEFAULT_LAYOUT[side + "_top"][0]).geometry()
            bottom = z.dock(zones.DEFAULT_LAYOUT[side + "_bottom"][0]).geometry()
            self.assertLess(top.bottom(), bottom.top() + 1)
            self.assertAlmostEqual(top.left(), bottom.left(), delta=2)
        # Нижняя зона - только под движком: боковые идут на всю высоту окна.
        console = z.dock("Scenario").geometry()
        self.assertGreater(console.left(), z.dock("Gamedata").geometry().right() - 2)
        self.assertLess(console.right(), z.dock("Settings").geometry().left() + 2)

    def test_panel_moved_to_another_zone_is_reported_there(self) -> None:
        window, z = self.make()
        z.restore()
        self.shown(window)
        z.move("Saves", "bottom")          # слева-снизу -> вниз
        z.move("Gamedata", "right_top")    # слева-сверху -> справа-сверху
        self.shown(window)
        self.assertEqual(z.zone_of("Saves"), "bottom")
        self.assertEqual(z.zone_of("Gamedata"), "right_top")
        self.assertEqual(z.zone_of("Levels"), "left_bottom")               # сосед остался на месте
        z.dock("Actor").setFloating(True)
        self.shown(window)
        self.assertEqual(z.zone_of("Actor"), zones.FLOATING)
        self.assertIn("Actor", z.layout()["right_bottom"])                 # в ini - по последней зоне
        self.assertIsNone(z.zone_of("No such panel"))

    def test_side_with_one_group_counts_as_the_top_zone(self) -> None:
        window, z = self.make()
        z.apply({"left_top": ["Gamedata", "Steps", "Levels", "Saves", "Spawner", "Story"]})
        self.shown(window)
        for key in ("Gamedata", "Steps", "Saves"):
            self.assertEqual(z.zone_of(key), "left_top")

    def test_layout_survives_a_restart(self) -> None:
        window, z = self.make(self.settings())
        z.restore()
        self.shown(window)
        z.move("Saves", "bottom")
        z.dock("World").hide()
        z.dock("Engine frame").show()
        window.resizeDocks([z.dock("Gamedata")], [444], Qt.Orientation.Horizontal)
        self.shown(window)
        width = z.dock("Gamedata").width()
        z.save()
        window.close()

        again, z2 = self.make(self.settings())
        self.assertTrue(z2.restore())            # точное состояние той же версии
        self.shown(again)
        self.assertEqual(z2.zone_of("Saves"), "bottom")
        self.assertEqual(z2.hidden(), ["World"])
        self.assertAlmostEqual(z2.dock("Gamedata").width(), width, delta=3)

    def test_ini_is_readable_and_can_be_edited_by_hand(self) -> None:
        window, z = self.make(self.settings())
        z.restore()
        self.shown(window)
        z.save()
        text = Path(self.ini).read_text(encoding="utf-8")
        self.assertIn("left_top=Gamedata,Spawner,Story", text.replace(" ", "").replace('"', ""))
        window.close()

        # Правка руками: другая версия схемы (state не читается) и свои списки зон.
        edited = self.settings()
        edited.setValue("zones/version", "1")
        edited.setValue("zones/left_top", "Saves,Levels")
        edited.setValue("zones/bottom", "Console,Gamedata")
        edited.setValue("zones/hidden", "Story")
        edited.sync()
        again, z2 = self.make(self.settings())
        self.assertFalse(z2.restore())
        self.shown(again)
        self.assertEqual(z2.layout()["left_top"][:2], ["Saves", "Levels"])
        self.assertEqual(z2.zone_of("Gamedata"), "bottom")
        self.assertEqual(z2.hidden(), ["Story"])

    def test_autosave_fires_after_a_change_and_not_before_restore(self) -> None:
        settings = self.settings()
        window, z = self.make(settings)
        z.schedule_save()
        self.assertFalse(z._timer.isActive(), "до restore() сохранять нечего")
        z.restore()
        self.shown(window)
        z._timer.stop()
        z.dock("World").hide()             # любое изменение: закрыли панель
        self.assertTrue(z._timer.isActive(), "изменение раскладки заводит таймер сохранения")
        z._timer.stop()
        z.move("Saves", "bottom")
        self.shown(window)
        self.assertTrue(z._timer.isActive(), "перенос панели заводит таймер сохранения")
        z._timer.timeout.emit()
        self.assertIn("Saves", zones.cfg.get_list(self.settings(), "zones/bottom"))

    def test_reset_returns_the_default_layout(self) -> None:
        window, z = self.make(self.settings())
        z.restore()
        self.shown(window)
        z.move("Saves", "bottom")
        z.dock("Actor").setFloating(True)
        z.dock("World").hide()
        self.shown(window)
        z.reset()
        self.shown(window)
        self.assertEqual(z.layout(), zones.DEFAULT_LAYOUT)
        self.assertEqual(z.hidden(), list(zones.DEFAULT_HIDDEN))
        self.assertFalse(z.dock("Actor").isFloating())

    def test_show_brings_a_hidden_tab_forward(self) -> None:
        window, z = self.make()
        z.restore()
        self.shown(window)
        z.show("Engine frame")
        self.shown(window)
        self.assertTrue(z.dock("Engine frame").isVisible())
        with self.assertRaises(ValueError):
            z.add("Saves", QLabel("again"))


if __name__ == "__main__":
    unittest.main()
