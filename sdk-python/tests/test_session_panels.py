"""net1406: вкладки сейвов и уровней (sdk/session_panels.py) и сборка панелей в зоны окна.

    python -m unittest discover -s tests -t .        (из каталога sdk-python)

Движок заменён записывающей заглушкой, набор ресурсов - временная папка.
"""

from __future__ import annotations

import os
import sys
import tempfile
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

try:
    from PyQt6.QtCore import QSettings, Qt, QThreadPool
    from PyQt6.QtWidgets import QApplication, QLabel, QMainWindow

    from sdk import loading, session_panels, zones
except Exception as error:   # нет PyQt6
    raise unittest.SkipTest(f"PyQt6 недоступен: {error}")


class FakeEngine:
    """Записывает, что у движка попросили."""

    def __init__(self, levels=(), current="") -> None:
        self.levels, self.current, self.calls = list(levels), current, []

    def level_list(self):
        return list(self.levels)

    def level_name(self):
        return self.current

    def jump_to_level(self, name):
        self.calls.append(("jump_to_level", name))

    def load_level_free(self, name):
        self.calls.append(("load_level_free", name))

    def load_save(self, name):
        self.calls.append(("load_save", name))

    def save_game(self, name):
        self.calls.append(("save_game", name))


class Folder(unittest.TestCase):
    def setUp(self) -> None:
        self._dir = tempfile.TemporaryDirectory()
        self.addCleanup(self._dir.cleanup)
        self.dir = Path(self._dir.name)

    def touch(self, relative: str, age: float = 0.0) -> Path:
        path = self.dir / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b"x")
        if age:
            stamp = time.time() - age
            os.utime(path, (stamp, stamp))
        return path


class SaveFiles(Folder):
    def test_saves_of_every_game_are_found_newest_first(self) -> None:
        self.touch("saves/alexander - quicksave.scop", age=10)      # Зов Припяти
        self.touch("saves/old.sav", age=500)                        # Тень Чернобыля, Чистое Небо
        self.touch("saves/Fresh.SCOP", age=1)                       # регистр расширения не важен
        self.touch("saves/alexander - quicksave.dds")               # картинка сейва - не сейв
        self.touch("saves/alexander - autosave.player.ltx")
        (self.dir / "saves" / "folder.scop").mkdir()                # папка с расширением сейва
        names = [p.name for p in session_panels.save_files(self.dir / "saves")]
        self.assertEqual(names, ["Fresh.SCOP", "alexander - quicksave.scop", "old.sav"])

    def test_no_folder_is_an_empty_list(self) -> None:
        self.assertEqual(session_panels.save_files(self.dir / "absent"), [])


class DiskLevels(Folder):
    def test_levels_are_folders_with_a_level_file(self) -> None:
        self.touch("gamedata/levels/zaton/level")
        self.touch("gamedata/levels/MP_Atp/level")
        self.touch("gamedata/levels/broken/level.geom")             # файла level нет - не уровень
        self.touch("gamedata/levels/readme.txt")
        self.assertEqual(session_panels.disk_levels(self.dir / "gamedata"), ["mp_atp", "zaton"])
        self.assertEqual(session_panels.disk_levels(self.dir / "nowhere"), [])


def wait_for(ready, seconds: float = 5.0) -> bool:
    """Крутить очередь событий, пока фоновое чтение не ответит (net1412: вкладки читают диск в потоке)."""
    app = QApplication.instance()
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        app.processEvents()
        if ready():
            return True
        time.sleep(0.005)
    return False


class Panels(Folder):
    @classmethod
    def setUpClass(cls) -> None:
        if sys.platform.startswith("linux") and not (os.environ.get("DISPLAY") or os.environ.get("WAYLAND_DISPLAY")):
            raise unittest.SkipTest("нет дисплея")
        cls.app = QApplication.instance() or QApplication(sys.argv[:1])

    def setUp(self) -> None:
        super().setUp()
        # Своё хранилище на тест: кеш данных - во временной папке, а не рядом с приложением.
        loading.use_store(loading.Store(self.dir / "cache"))
        self.addCleanup(loading.use_store, None)
        # Фоновые чтения должны закончиться до удаления временной папки (уборка идёт с конца).
        self.addCleanup(QThreadPool.globalInstance().waitForDone)

    def test_saves_tab_lists_call_of_pripyat_saves_and_loads_by_name(self) -> None:
        self.touch("saves/alexander - quicksave.scop", age=5)
        self.touch("saves/alexander - выброс.scop", age=50)
        engine = FakeEngine()
        panel = session_panels.SavesPanel(engine, self.dir / "saves")
        self.addCleanup(panel.deleteLater)
        self.assertEqual(panel.list.count(), 0)          # папка читается в фоне - окно не ждёт
        self.assertTrue(panel.busy.busy)
        self.assertTrue(wait_for(lambda: panel.list.count() == 2))
        self.assertFalse(panel.busy.busy)
        self.assertEqual([panel.list.item(i).text() for i in range(panel.list.count())],
                         ["alexander - quicksave", "alexander - выброс"])
        panel.list.setCurrentRow(1)
        panel._load()
        self.assertEqual(engine.calls, [("load_save", "alexander - выброс")])   # имя с пробелами - целиком

        panel.set_dir(self.dir / "absent")
        self.assertTrue(wait_for(lambda: not panel.busy.busy))
        self.assertEqual(panel.list.count(), 0)

    def test_levels_tab_adds_levels_missing_from_the_game_graph(self) -> None:
        for name in ("zaton", "jupiter", "mp_atp", "mp_pool"):
            self.touch(f"gamedata/levels/{name}/level")
        engine = FakeEngine(levels=["zaton", "jupiter", "pripyat"], current="zaton")
        panel = session_panels.LevelsPanel(engine)
        self.addCleanup(panel.deleteLater)
        panel._timer.stop()
        panel.set_gamedata(self.dir / "gamedata")
        panel.reload()
        self.assertEqual(panel.list.count(), 3)          # граф игры - сразу; папка уровней ещё читается
        self.assertTrue(wait_for(lambda: panel._disk is not None))
        panel.reload()

        role = Qt.ItemDataRole.UserRole
        rows = [(panel.list.item(i).data(role), bool(panel.list.item(i).data(role + 1)))
                for i in range(panel.list.count())]
        self.assertEqual(rows, [("zaton", False), ("jupiter", False), ("pripyat", False),
                                ("mp_atp", True), ("mp_pool", True)])      # граф - как был, сетевые - в конце

        jumped = []
        panel.jumped.connect(jumped.append)
        panel.list.setCurrentRow(1)
        panel._jump()
        panel.list.setCurrentRow(3)
        panel._jump()
        self.assertEqual(engine.calls, [("jump_to_level", "jupiter"), ("load_level_free", "mp_atp")])
        self.assertEqual(jumped, ["jupiter", "mp_atp"])

    def test_levels_tab_waits_for_the_engine(self) -> None:
        self.touch("gamedata/levels/mp_atp/level")
        panel = session_panels.LevelsPanel(FakeEngine(levels=[]))
        self.addCleanup(panel.deleteLater)
        panel._timer.stop()
        panel.set_gamedata(self.dir / "gamedata")
        panel.reload()
        self.assertEqual(panel.list.count(), 0)      # движок не поднят - переходить некуда и нечем

    def test_tab_pages_become_zone_docks(self) -> None:
        """Как в главном окне: страницы вынимаются из панелей-владельцев и встают доками по зонам."""
        from sdk.panels import ConsolePanel, ResourcesPanel, StepsPanel

        (self.dir / "gamedata").mkdir()
        window = QMainWindow()
        window.resize(1400, 900)
        window.setCentralWidget(QLabel("engine"))
        self.addCleanup(lambda: (window.close(), window.deleteLater(), self.app.processEvents()))
        settings = QSettings(str(self.dir / "settings.ini"), QSettings.Format.IniFormat)

        resources = ResourcesPanel(self.dir / "gamedata", None)     # без движка: только дерево файлов
        console = ConsolePanel(None)
        z = zones.Zones(window, settings)
        z.add("Steps", StepsPanel())
        for owner in (resources, console):
            pages = owner.take_tabs()
            self.assertEqual(owner.count(), 0)
            for key, page in pages:
                z.add(key, page, scroll=owner is not console)
            owner.setParent(window)
            owner.hide()
        z.restore()
        window.show()
        for _ in range(5):
            self.app.processEvents()

        self.assertEqual(z.keys(), ["Steps", "Gamedata", "Console"])
        self.assertEqual(z.zone_of("Gamedata"), "left_top")
        self.assertEqual(z.zone_of("Steps"), "left_bottom")
        self.assertEqual(z.zone_of("Console"), "bottom")
        self.assertTrue(resources.tree.isVisible(), "страница дерева файлов показана в своём доке")
        self.assertTrue(console.input.isVisible())
        self.assertFalse(resources.isVisible())
        resources.retranslate()                    # владельцы по-прежнему переводят свои страницы
        console.retranslate()
        z.retranslate()
        z.save()
        self.assertEqual(zones.cfg.get_list(settings, "zones/bottom"), ["Console"])


if __name__ == "__main__":
    unittest.main()
