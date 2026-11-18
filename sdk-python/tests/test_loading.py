"""net1412: данные вкладок - чтение в фоне, полоса загрузки, кеш до изменения gamedata (sdk/loading.py).

    python -m unittest discover -s tests -t .        (из каталога sdk-python)

Набор ресурсов - временная папка с парой конфигов; движок не нужен.
"""

from __future__ import annotations

import os
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

try:
    from PyQt6.QtCore import QThreadPool
    from PyQt6.QtWidgets import QApplication, QWidget

    from sdk import datasets, loading
    from sdk.loading import Binding, BusyBar, Dataset, Store, Watch, fingerprint
    from sdk.spawner_panel import SpawnerPanel
    from sdk.story_panel import StoryPanel
except Exception as error:   # нет PyQt6
    raise unittest.SkipTest(f"PyQt6 недоступен: {error}")


def wait_for(ready, seconds: float = 5.0) -> bool:
    app = QApplication.instance()
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        app.processEvents()
        if ready():
            return True
        time.sleep(0.005)
    return False


class Gamedata(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        if sys.platform.startswith("linux") and not (os.environ.get("DISPLAY") or os.environ.get("WAYLAND_DISPLAY")):
            raise unittest.SkipTest("нет дисплея")
        cls.app = QApplication.instance() or QApplication(sys.argv[:1])

    def setUp(self) -> None:
        self._dir = tempfile.TemporaryDirectory()
        self.addCleanup(self._dir.cleanup)
        self.addCleanup(QThreadPool.globalInstance().waitForDone)   # раньше удаления папки
        self.root = Path(self._dir.name)
        self.gamedata = self.root / "gamedata"
        self.cache = self.root / "cache"
        self.stamp = time.time() - 1000

    def write(self, relative: str, text: str = "x") -> Path:
        """Файл в gamedata. Время изменения каждый раз новое - как у настоящей правки."""
        path = self.gamedata / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(text.encode("cp1251"))
        self.stamp += 10
        os.utime(path, (self.stamp, self.stamp))
        return path

    def store(self) -> Store:
        made = Store(self.cache)
        datasets.register_forget(made)
        made._run_forget()   # как новый запуск: кеши модулей пусты
        return made

    def configs(self) -> None:
        self.write("configs/weapons/w_ak74.ltx", "[wpn_base]\nclass = WP_AK74\ninv_weight = 3\n"
                                                 "[wpn_ak74]:wpn_base\ninv_name = st_ak74\n"
                                                 "inv_grid_x = 0\ninv_grid_y = 0\ninv_grid_width = 2\ninv_grid_height = 1\n")
        self.write("configs/creatures/m_dog.ltx", "[m_dog_e]\nclass = SM_DOG_S\n[dog_normal]:m_dog_e\n")
        self.write("configs/localization.ltx", "[string_table]\nlanguage = rus\n")
        self.write("configs/text/rus/st_items.xml",
                   '<string_table><string id="st_ak74"><text>АК-74</text></string></string_table>')


class Fingerprint(Gamedata):
    WATCH = (Watch(("config", "configs"), (".ltx",)),)

    def test_edit_add_and_remove_change_it_and_other_files_do_not(self) -> None:
        self.configs()
        first = fingerprint(self.gamedata, self.WATCH)
        self.assertEqual(first, fingerprint(self.gamedata, self.WATCH))

        self.write("configs/text/rus/st_items.xml", "<other/>")          # не .ltx - не отслеживается
        self.write("textures/act/act_dog.dds")                             # и не та папка
        self.assertEqual(first, fingerprint(self.gamedata, self.WATCH))

        edited = self.write("configs/creatures/m_dog.ltx", "[m_dog_e]\nclass = SM_DOG_S\n")
        second = fingerprint(self.gamedata, self.WATCH)
        self.assertNotEqual(first, second)

        self.write("configs/creatures/m_cat.ltx", "[cat]\nclass = SM_CAT_S\n")
        third = fingerprint(self.gamedata, self.WATCH)
        self.assertNotEqual(second, third)

        edited.unlink()
        self.assertNotEqual(third, fingerprint(self.gamedata, self.WATCH))

    def test_names_only_watch_ignores_file_contents(self) -> None:
        watch = (Watch(("sounds",), (".ogg",), content=False),)
        self.write("sounds/characters_voice/hello.ogg")
        first = fingerprint(self.gamedata, watch)
        self.write("sounds/characters_voice/hello.ogg", "другое содержимое")
        self.assertEqual(first, fingerprint(self.gamedata, watch))        # список имён тот же
        self.write("sounds/characters_voice/bye.ogg")
        self.assertNotEqual(first, fingerprint(self.gamedata, watch))

    def test_missing_folder_is_not_an_error(self) -> None:
        self.assertEqual(fingerprint(self.gamedata, self.WATCH), fingerprint(self.gamedata, self.WATCH))


class Cache(Gamedata):
    def counted(self, persist: bool = True):
        calls = []

        def build(gamedata, report, _store):
            calls.append(threading.get_ident())
            report(1, 2)
            return sorted(p.name for p in (gamedata / "configs").rglob("*.ltx"))

        return Dataset("names", build, (Watch(("configs",), (".ltx",)),), persist=persist), calls

    def fetch(self, store, dataset):
        got = []
        store.fetch(dataset, self.gamedata, got.append)
        self.assertTrue(wait_for(lambda: bool(got)))
        return got[0]

    def test_built_off_the_main_thread_once_then_served_from_memory(self) -> None:
        self.configs()
        dataset, calls = self.counted()
        store = self.store()

        got = []
        store.fetch(dataset, self.gamedata, got.append)
        self.assertEqual(got, [])                                # ответа ещё нет - окно не ждёт
        self.assertTrue(wait_for(lambda: bool(got)))
        self.assertEqual(got[0], ["localization.ltx", "m_dog.ltx", "w_ak74.ltx"])
        self.assertEqual(len(calls), 1)
        self.assertNotEqual(calls[0], threading.get_ident())     # сборщик - не в главном потоке

        again = []
        store.fetch(dataset, self.gamedata, again.append)
        self.assertEqual(again, got)                             # из памяти - сразу, без потока
        self.assertEqual(len(calls), 1)

    def test_next_launch_reads_the_disk_cache_until_gamedata_changes(self) -> None:
        self.configs()
        dataset, calls = self.counted()
        first = self.fetch(self.store(), dataset)
        self.assertEqual(len(calls), 1)

        self.assertEqual(self.fetch(self.store(), dataset), first)       # «новый запуск»: с диска
        self.assertEqual(len(calls), 1)

        self.write("configs/creatures/m_cat.ltx", "[cat]\nclass = SM_CAT_S\n")
        self.assertIn("m_cat.ltx", self.fetch(self.store(), dataset))    # gamedata изменилась - пересборка
        self.assertEqual(len(calls), 2)

    def test_memory_only_dataset_is_not_written(self) -> None:
        self.configs()
        dataset, calls = self.counted(persist=False)
        self.fetch(self.store(), dataset)
        self.fetch(self.store(), dataset)
        self.assertEqual(len(calls), 2)
        self.assertEqual(list(self.cache.rglob("*.pkl")), [])

    def test_broken_cache_file_is_rebuilt(self) -> None:
        self.configs()
        dataset, calls = self.counted()
        first = self.fetch(self.store(), dataset)
        for path in self.cache.rglob("*.pkl"):
            path.write_bytes(b"not a pickle")
        self.assertEqual(self.fetch(self.store(), dataset), first)
        self.assertEqual(len(calls), 2)

    def test_two_requests_at_once_build_once(self) -> None:
        self.configs()
        dataset, calls = self.counted()
        store = self.store()
        got = []
        store.fetch(dataset, self.gamedata, got.append)
        store.fetch(dataset, self.gamedata, got.append)
        self.assertTrue(wait_for(lambda: len(got) == 2))
        self.assertEqual(len(calls), 1)

    def test_builder_error_arrives_as_a_value(self) -> None:
        def build(_gamedata, _report, _store):
            raise ValueError("сломано")

        result = self.fetch(self.store(), Dataset("bad", build, ()))
        self.assertIsInstance(result, ValueError)

    def test_recheck_reports_only_what_changed(self) -> None:
        self.configs()
        self.write("sounds/a.ogg")
        names, _calls = self.counted()
        sounds = Dataset("sounds", lambda g, _r, _s: sorted(p.name for p in (g / "sounds").iterdir()),
                         (Watch(("sounds",), (".ogg",), content=False),))
        store = self.store()
        self.fetch(store, names)
        self.fetch(store, sounds)

        seen = []
        store.changed.connect(lambda which, root: seen.append((set(which), root)))
        self.assertTrue(store.recheck(force=True))
        self.assertTrue(wait_for(lambda: not store._rechecking))
        self.assertEqual(seen, [])                                # ничего не менялось

        self.write("sounds/b.ogg")
        self.assertTrue(store.recheck(force=True))
        self.assertTrue(wait_for(lambda: bool(seen)))
        self.assertEqual(seen, [({"sounds"}, str(self.gamedata))])
        self.assertIsNone(store.peek(sounds, self.gamedata))
        self.assertIsNotNone(store.peek(names, self.gamedata))    # конфиги не трогали - остались в памяти
        self.assertEqual(self.fetch(store, sounds), ["a.ogg", "b.ogg"])

    def test_recheck_is_throttled(self) -> None:
        self.configs()
        names, _calls = self.counted()
        store = self.store()
        self.fetch(store, names)
        self.assertTrue(store.recheck())
        self.assertTrue(wait_for(lambda: not store._rechecking))
        self.assertFalse(store.recheck())                         # окно активируется и по пустякам


class Widgets(Gamedata):
    def setUp(self) -> None:
        super().setUp()
        loading.use_store(self.store())
        self.addCleanup(loading.use_store, None)

    def test_binding_loads_on_first_show_and_reloads_after_a_change(self) -> None:
        self.configs()
        dataset, calls = Cache.counted(self)
        owner = QWidget()
        self.addCleanup(owner.deleteLater)
        busy = BusyBar(owner)
        applied = []
        binding = Binding(owner, dataset, applied.append, busy)

        binding.set_gamedata(self.gamedata)
        self.assertEqual(calls, [])                               # вкладка скрыта - диск не трогаем
        owner.show()
        binding.ensure()
        self.assertTrue(busy.busy)
        self.assertTrue(wait_for(lambda: bool(applied)))
        self.assertFalse(busy.busy)
        self.assertTrue(binding.loaded)

        binding.ensure()                                          # повторный показ - ничего не делает
        self.assertEqual(len(applied), 1)

        self.write("configs/creatures/m_cat.ltx", "[cat]\nclass = SM_CAT_S\n")
        loading.store().recheck(force=True)
        self.assertTrue(wait_for(lambda: len(applied) == 2))      # видимая вкладка перечиталась сама
        self.assertIn("m_cat.ltx", applied[1])

    def test_hidden_tab_reloads_on_next_show(self) -> None:
        self.configs()
        dataset, calls = Cache.counted(self)
        owner = QWidget()
        self.addCleanup(owner.deleteLater)
        applied = []
        binding = Binding(owner, dataset, applied.append)
        binding.set_gamedata(self.gamedata)
        owner.show()
        binding.ensure()
        self.assertTrue(wait_for(lambda: bool(applied)))

        owner.hide()
        loading.store().invalidate(self.gamedata)
        self.app.processEvents()
        self.assertEqual(len(calls), 1)                           # скрыта - не читает
        self.assertFalse(binding.loaded)
        owner.show()
        binding.ensure()
        self.assertTrue(wait_for(lambda: len(applied) == 2))

    def test_stale_answer_is_dropped_when_the_resource_set_changes(self) -> None:
        self.configs()
        release = threading.Event()

        def build(gamedata, _report, _store):
            release.wait(5)
            return gamedata.name

        owner = QWidget()
        self.addCleanup(owner.deleteLater)
        owner.show()
        applied = []
        binding = Binding(owner, Dataset("slow", build, (), persist=False), applied.append)
        binding.set_gamedata(self.gamedata)
        other = self.root / "other"
        binding.set_gamedata(other)                               # сменили набор, пока первый читался
        release.set()
        self.assertTrue(wait_for(lambda: bool(applied)))
        QThreadPool.globalInstance().waitForDone()
        self.app.processEvents()
        self.assertEqual(applied, ["other"])

    def test_sections_dataset_resolves_inheritance_and_labels(self) -> None:
        self.configs()
        data = loading.store().resolve(datasets.SECTIONS, self.gamedata)
        by_name = {s.name: s for s in data["sections"]}
        self.assertEqual(by_name["wpn_ak74"].clsid, "WP_AK74")    # class - у предка
        self.assertEqual(by_name["dog_normal"].group, "creature")
        self.assertEqual(data["labels"]["wpn_ak74"], "АК-74  ·  wpn_ak74")
        self.assertEqual([s.name for s in datasets.carriable(data)], ["wpn_ak74"])
        lists = loading.store().resolve(datasets.ACTOR_LISTS, self.gamedata)
        self.assertEqual(lists["items"], [("АК-74  ·  wpn_ak74", "wpn_ak74")])

    def test_spawner_shows_a_bar_then_the_list_and_follows_gamedata(self) -> None:
        self.configs()
        panel = SpawnerPanel()
        self.addCleanup(panel.deleteLater)
        panel.set_gamedata(self.gamedata)
        panel.show()
        self.assertEqual(panel.tree.topLevelItemCount(), 0)       # показана сразу, пустой
        self.assertTrue(panel.busy.busy)
        self.assertTrue(wait_for(lambda: panel.tree.topLevelItemCount() > 0))
        self.assertFalse(panel.busy.busy)
        before = int(panel.count.text())
        self.assertGreaterEqual(before, 2)

        self.write("configs/creatures/m_cat.ltx", "[cat_normal]\nclass = SM_CAT_S\n")
        loading.store().recheck(force=True)
        self.assertTrue(wait_for(lambda: panel.count.text() == str(before + 1)))

    def test_story_panel_reads_in_the_background(self) -> None:
        self.configs()
        self.write("configs/gameplay/dialogs.xml",
                   '<game_dialogs><dialog id="hello_dialog"><phrase_list><phrase id="0">'
                   '<text>st_ak74</text></phrase></phrase_list></dialog></game_dialogs>')
        panel = StoryPanel()
        self.addCleanup(panel.deleteLater)
        panel.set_gamedata(self.gamedata)
        panel.show()
        self.assertEqual(panel.list.count(), 0)
        self.assertTrue(wait_for(lambda: panel.list.count() == 1))
        self.assertIn("hello_dialog", panel.list.item(0).text())


if __name__ == "__main__":
    unittest.main()
