"""Dockable panels: resources, steps, console.

Each panel is a QTabWidget from the start, because every one of them is meant
to grow more tabs later (script viewer, XML, mission and dialogue editors on
the left/centre; other asset views on the right).
"""

from __future__ import annotations

import shutil
from pathlib import Path

from PyQt6.QtCore import QDir, Qt, pyqtSignal
from PyQt6.QtGui import QFileSystemModel, QIcon
from PyQt6.QtWidgets import (
    QComboBox, QFileIconProvider, QHBoxLayout, QInputDialog, QLabel, QLineEdit,
    QListWidget, QListWidgetItem, QMenu, QMessageBox, QPlainTextEdit,
    QPushButton, QTabWidget, QTreeView, QVBoxLayout, QWidget,
)

from . import backups, filetypes
from .i18n import tr
from .widgets import KeyedTabs
from .revert_bar import RevertBar
from .settings_panel import SettingsPanel
from .session_panels import ActorPanel, LevelsPanel, SavesPanel
from .light_panel import LightPanel
from .camera_panel import CameraPanel
from .spawner_panel import SpawnerPanel
from .story_panel import StoryPanel
from .scenario_panel import ScenarioPanel
from .docs_panel import DocsPanel
from .reputation_panel import ReputationPanel
from .staging_panel import StagingPanel
from .world_panel import WorldPanel
from .pom_panel import PomPanel
from .console_input import ConsoleInput


class KindIconProvider(QFileIconProvider):
    """Значок по типу ресурса, а не по системной ассоциации.

    Системные иконки Windows на тёмной теме выглядят чужеродно, а половина
    расширений gamedata ей всё равно неизвестна — .ogf, .cform, .omf.
    """

    def icon(self, info):  # noqa: N802 - именование Qt
        if isinstance(info, QFileIconProvider.IconType):
            return super().icon(info)
        if info.isDir():
            return super().icon(info)
        return filetypes.icon_for_name(info.fileName())


class ResourcesPanel(KeyedTabs, QTabWidget):
    """gamedata as a lazily expanded tree.

    QFileSystemModel populates a directory only when it is expanded, which is
    the point: gamedata here is ~6 GB and tens of thousands of files, and any
    eager walk of it takes minutes.
    """

    file_activated = pyqtSignal(str)

    def __init__(self, gamedata: Path, engine=None, saves_dir: Path | None = None,
                 on_engine_restart=None) -> None:
        super().__init__()
        self._on_engine_restart = on_engine_restart
        self.setTabPosition(QTabWidget.TabPosition.North)

        self._init_tabs()

        self.model = QFileSystemModel(self)
        self.model.setRootPath(str(gamedata))
        self.model.setFilter(QDir.Filter.AllDirs | QDir.Filter.Files | QDir.Filter.NoDotAndDotDot)
        self._icons = KindIconProvider()
        self.model.setIconProvider(self._icons)
        # Не подходящее под фильтр показывается серым, а не исчезает: в дереве
        # важно видеть, где лежит найденное, а не только что оно есть.
        self.model.setNameFilterDisables(True)

        self.tree = QTreeView()
        self.tree.setModel(self.model)
        self.tree.setRootIndex(self.model.index(str(gamedata)))
        self.tree.setHeaderHidden(False)
        for column in (1, 2, 3):  # size / type / date - noise in a narrow dock
            self.tree.hideColumn(column)
        self.tree.setAnimated(False)
        self.tree.doubleClicked.connect(self._on_activated)
        self.tree.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
        self.tree.customContextMenuRequested.connect(self._tree_menu)

        # Операции с файлами — и кнопками, и правым щелчком. Кнопками, потому
        # что о существовании контекстного меню надо догадаться; правым щелчком,
        # потому что так быстрее, когда уже знаешь.
        self.btn_new = QPushButton(tr("New file"))
        self.btn_new.clicked.connect(self._new_file)
        self.btn_edit = QPushButton(tr("Edit"))
        self.btn_edit.clicked.connect(self._edit_selected)
        self.btn_delete = QPushButton(tr("Delete"))
        self.btn_delete.clicked.connect(self._delete_selected)

        file_row = QHBoxLayout()
        for button in (self.btn_new, self.btn_edit, self.btn_delete):
            file_row.addWidget(button)
        file_row.addStretch(1)

        # Правки, которые SDK вносит сам — ради совместимости движка, а не по
        # просьбе пользователя. Живут они не во вкладке, а прямо в файлах
        # набора, поэтому и кнопка возврата стоит здесь, у дерева файлов.
        self.compat_revert = RevertBar()
        self.compat_revert.set_paths(backups.compat_edits(gamedata))

        self.tree_filter = QLineEdit()
        self.tree_filter.setPlaceholderText(tr("Filter by name, e.g. wpn_ak*"))
        self.tree_filter.textChanged.connect(self._apply_tree_filter)

        self.tree_kind = QComboBox()
        self.tree_kind.addItem(tr("All types"), "")
        for kind in filetypes.KINDS:
            self.tree_kind.addItem(filetypes.icon_for(kind), tr(kind.label), kind.key)
        self.tree_kind.currentIndexChanged.connect(self._apply_tree_filter)

        filter_row = QHBoxLayout()
        filter_row.setContentsMargins(0, 0, 0, 0)
        filter_row.addWidget(self.tree_filter, 1)
        filter_row.addWidget(self.tree_kind)

        tree_page = QWidget()
        tree_layout = QVBoxLayout(tree_page)
        tree_layout.setContentsMargins(0, 0, 0, 0)
        tree_layout.addLayout(filter_row)
        tree_layout.addWidget(self.tree, 1)
        tree_layout.addLayout(file_row)
        tree_layout.addWidget(self.compat_revert)
        self._add_tab("Gamedata", tree_page)

        self.settings_panel = SettingsPanel(engine) if engine is not None else None
        if self.settings_panel is not None:
            # Корень установки, а не gamedata: привязки движок пишет в
            # _appdata_/user.ltx рядом с ней, а не внутрь неё.
            self.settings_panel.set_root(Path(gamedata).parent)
            self._add_tab("Settings", self.settings_panel)

        self.world_panel = WorldPanel(engine) if engine is not None else None
        if self.world_panel is not None:
            self._add_tab("World", self.world_panel)

        # net1050 (dg_plan 6г): параллакс-материал под прицелом
        self.pom_panel = PomPanel(engine) if engine is not None else None
        if self.pom_panel is not None:
            self.pom_panel.set_gamedata(gamedata)
            self._add_tab("Parallax", self.pom_panel)

        self.budget_panel = None  # Frame-budget tab removed

        if engine is not None:
            self.light_panel = LightPanel(engine)
            self.light_panel.connect_live()
            self.camera_panel = CameraPanel(engine)
            self.spawner_panel = SpawnerPanel()
            self.spawner_panel.set_gamedata(gamedata)
            self.story_panel = StoryPanel()
            self.story_panel.set_gamedata(gamedata)
            self.staging_panel = StagingPanel(engine)
            self.staging_panel.set_gamedata(gamedata)
            self.reputation_panel = ReputationPanel(engine)
            self.reputation_panel.set_gamedata(gamedata)
            self.profiler_panel = None  # Lua-profile tab removed
            # Docs open in a separate window from the toolbar, not as a tab.
            self.docs_panel = DocsPanel(Path(__file__).resolve().parent.parent)
            self.docs_panel.set_gamedata(gamedata)
            self.levels_panel = LevelsPanel(engine)
            self.levels_panel.set_gamedata(gamedata)
            self.actor_panel = ActorPanel(engine)
            self.actor_panel.set_gamedata(gamedata)
            self.saves_panel = SavesPanel(engine, saves_dir or gamedata.parent / "_appdata_" / "savedgames")
            self._add_tab("Light", self.light_panel)
            self._add_tab("Cameras", self.camera_panel)
            self._add_tab("Spawner", self.spawner_panel)
            self._add_tab("Story", self.story_panel)
            self._add_tab("Staging", self.staging_panel)
            self._add_tab("Relations", self.reputation_panel)
            self._add_tab("Levels", self.levels_panel)
            self._add_tab("Actor", self.actor_panel)
            self._add_tab("Saves", self.saves_panel)
        else:
            self.light_panel = self.staging_panel = self.profiler_panel = None
            self.camera_panel = None
            self.spawner_panel = None
            self.story_panel = None
            self.budget_panel = None
            self.reputation_panel = None
            self.docs_panel = self.levels_panel = None
            self.actor_panel = self.saves_panel = None

    def set_root(self, gamedata: Path) -> None:
        if getattr(self, "pom_panel", None) is not None:
            self.pom_panel.set_gamedata(gamedata)
        self.model.setRootPath(str(gamedata))
        self.tree.setRootIndex(self.model.index(str(gamedata)))
        self.compat_revert.set_paths(backups.compat_edits(gamedata))
        if self.actor_panel is not None:
            self.actor_panel.set_gamedata(gamedata)
        if self.staging_panel is not None:
            self.staging_panel.set_gamedata(gamedata)
        if self.reputation_panel is not None:
            self.reputation_panel.set_gamedata(gamedata)
        if self.docs_panel is not None:
            self.docs_panel.set_gamedata(gamedata)
        if self.spawner_panel is not None:
            self.spawner_panel.set_gamedata(gamedata)
        if self.story_panel is not None:
            self.story_panel.set_gamedata(gamedata)

    def set_engine(self, engine) -> None:
        """Перепривязка после перезапуска движка: панель настроек держит
        ссылку на Engine, а он при смене ресурсов создаётся заново."""
        if self.settings_panel is not None:
            self.settings_panel.set_engine(engine)
        if self.world_panel is not None:
            self.world_panel.set_engine(engine)
        if self.pom_panel is not None:
            self.pom_panel.set_engine(engine)
        # «Документация» сюда не входит намеренно: она читает файлы с диска и
        # про движок не знает вовсе.
        for panel in (self.light_panel, self.camera_panel, self.staging_panel, self.reputation_panel,
                      self.profiler_panel, self.levels_panel, self.actor_panel,
                      self.saves_panel, self.budget_panel):
            if panel is not None:
                panel.set_engine(engine)

    # -- фильтр дерева -----------------------------------------------------

    def _apply_tree_filter(self, *_args) -> None:
        needle = self.tree_filter.text().strip()
        kind_key = self.tree_kind.currentData() or ""
        kind = filetypes.kind_by_key(kind_key) if kind_key else None

        if not needle and kind is None:
            self.model.setNameFilters([])
            return

        # Маску без звёздочек пользователь почти наверняка имел в виду как
        # «содержит», а не «называется ровно так».
        if needle and not any(ch in needle for ch in "*?"):
            needle = f"*{needle}*"

        if kind is None:
            self.model.setNameFilters([needle])
        elif not needle:
            self.model.setNameFilters(kind.patterns)
        else:
            stem = needle.rstrip("*")
            self.model.setNameFilters([f"{stem}*{suffix}" for suffix in kind.suffixes])

    def retranslate(self) -> None:
        self.compat_revert.retranslate()
        self.tree_filter.setPlaceholderText(tr("Filter by name, e.g. wpn_ak*"))
        self.tree_kind.setItemText(0, tr("All types"))
        for index, kind in enumerate(filetypes.KINDS, start=1):
            self.tree_kind.setItemText(index, tr(kind.label))

        self.retranslate_tabs()

    # -- операции с файлами -------------------------------------------------
    #
    # Работаем прямо в gamedata набора, то есть в файлах игры. Поэтому удаление
    # спрашивает подтверждение с прямым текстом о последствиях, а не «вы
    # уверены?»: набор ресурсов - это чужая работа на десятки гигабайт, и
    # восстановить удалённое из него неоткуда.

    def _selected_path(self) -> Path | None:
        index = self.tree.currentIndex()
        if not index.isValid():
            return None
        return Path(self.model.filePath(index))

    def _target_dir(self) -> Path:
        """Папка, в которой создавать: выбранная, либо та, где лежит файл."""
        selected = self._selected_path()
        if selected is None:
            return Path(self.model.rootPath())
        return selected if selected.is_dir() else selected.parent

    def _tree_menu(self, point) -> None:
        menu = QMenu(self.tree)
        menu.addAction(tr("New file"), self._new_file)
        selected = self._selected_path()
        if selected is not None and selected.is_file():
            menu.addAction(tr("Edit"), self._edit_selected)
        if selected is not None:
            menu.addSeparator()
            menu.addAction(tr("Delete"), self._delete_selected)
        menu.exec(self.tree.viewport().mapToGlobal(point))

    def _new_file(self) -> None:
        folder = self._target_dir()
        name, ok = QInputDialog.getText(
            self, tr("New file"), f"{folder}\n\n{tr('File name with extension')}:")
        name = name.strip()
        if not ok or not name:
            return

        # Имя, а не путь: «..\..\что-нибудь» из поля ввода не должно уводить
        # запись за пределы выбранной папки.
        if Path(name).name != name:
            QMessageBox.warning(self, tr("New file"), tr("The name must not contain a path"))
            return

        path = folder / name
        if path.exists():
            QMessageBox.warning(self, tr("New file"), f"{name}: {tr('already exists')}")
            return

        try:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text("", encoding="cp1251")
        except OSError as error:
            QMessageBox.warning(self, tr("New file"), str(error))
            return

        self.file_activated.emit(str(path))

    def _edit_selected(self) -> None:
        selected = self._selected_path()
        if selected is not None and selected.is_file():
            self.file_activated.emit(str(selected))

    def _delete_selected(self) -> None:
        selected = self._selected_path()
        if selected is None:
            return

        what = tr("folder and everything in it") if selected.is_dir() else tr("file")
        answer = QMessageBox.warning(
            self, tr("Delete"),
            f"{selected}\n\n"
            f"{tr('This deletes the')} {what} {tr('from the game resource set.')}\n"
            f"{tr('There is no undo, and the game may stop working without it.')}",
            QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.Cancel,
            QMessageBox.StandardButton.Cancel)
        if answer != QMessageBox.StandardButton.Yes:
            return

        try:
            if selected.is_dir():
                shutil.rmtree(selected)
            else:
                selected.unlink()
        except OSError as error:
            QMessageBox.warning(self, tr("Delete"), str(error))

    def _on_activated(self, index) -> None:
        path = self.model.filePath(index)
        if Path(path).is_file():
            self.file_activated.emit(path)


class StepsPanel(QTabWidget):
    """Recorded input steps, and the controls to replay them."""

    play_requested = pyqtSignal()
    stop_requested = pyqtSignal()
    clear_requested = pyqtSignal()

    def __init__(self) -> None:
        super().__init__()
        self.list = QListWidget()

        self.btn_play = play = QPushButton(tr("Play"))
        self.btn_stop = stop = QPushButton(tr("Stop"))
        self.btn_clear = clear = QPushButton(tr("Clear"))
        play.clicked.connect(self.play_requested)
        stop.clicked.connect(self.stop_requested)
        clear.clicked.connect(self.clear_requested)

        buttons = QHBoxLayout()
        buttons.addWidget(play)
        buttons.addWidget(stop)
        buttons.addWidget(clear)

        self.summary = QLabel(tr("no steps recorded"))
        self.summary.setWordWrap(True)
        self._count = 0
        self._duration = 0.0

        page = QWidget()
        layout = QVBoxLayout(page)
        layout.setContentsMargins(4, 4, 4, 4)
        layout.addWidget(self.list, 1)
        layout.addWidget(self.summary)
        layout.addLayout(buttons)

        self.addTab(page, tr("Steps"))

    def set_steps(self, descriptions: list[str], duration: float) -> None:
        self.list.clear()
        for text in descriptions:
            self.list.addItem(QListWidgetItem(text))
        self._count, self._duration = len(descriptions), duration
        self._refresh_summary()

    def _refresh_summary(self) -> None:
        if self._count:
            self.summary.setText(f"{self._count} {tr('steps recorded')}, {self._duration:.1f} s")
        else:
            self.summary.setText(tr("no steps recorded"))

    def retranslate(self) -> None:
        self.setTabText(0, tr("Steps"))
        self.btn_play.setText(tr("Play"))
        self.btn_stop.setText(tr("Stop"))
        self.btn_clear.setText(tr("Clear"))
        self._refresh_summary()


class ConsolePanel(KeyedTabs, QTabWidget):
    """Сценарий, лог движка и командная строка в его консоль.

    Сценарий стоит первым намеренно: там идёт работа, а лог смотрят, когда
    что-то пошло не так. Вкладок стало две, поэтому они адресуются ключами и
    прячутся поштучно - тем же механизмом, что и вкладки ресурсов.
    """

    command_entered = pyqtSignal(str)

    def __init__(self, engine=None) -> None:
        super().__init__()
        self._init_tabs()
        self.scenario_panel = ScenarioPanel(engine) if engine is not None else None
        if self.scenario_panel is not None:
            self._add_tab("Scenario", self.scenario_panel)

        self.output = QPlainTextEdit()
        self.output.setReadOnly(True)
        self.output.setMaximumBlockCount(5000)  # the engine log grows fast
        self.output.setMinimumHeight(40)  # net567: окно не выше экрана - строка ввода видна
        self.output.setStyleSheet("font-family: Consolas, monospace; font-size: 11px;")

        # net454: автодополнение (Tab, список по мере набора) и история (вверх/вниз)
        self.input = ConsoleInput(engine)
        self.input.setPlaceholderText(f"{tr('engine console command')}, jump_to_level l02_garbage")
        self.input.returnPressed.connect(self._submit)
        self.hint = QLabel()
        self.hint.setStyleSheet("color: gray; font-family: Consolas, monospace; font-size: 11px;")
        self.hint.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)
        self.hint.setVisible(False)
        self.input.hint_changed.connect(self._show_hint)

        page = QWidget()
        layout = QVBoxLayout(page)
        layout.setContentsMargins(4, 4, 4, 4)
        layout.setSpacing(4)
        layout.addWidget(self.output, 1)
        layout.addWidget(self.input)
        layout.addWidget(self.hint)

        self._add_tab("Console", page)

    def _show_hint(self, text: str) -> None:
        self.hint.setText(text)
        self.hint.setVisible(bool(text))

    def retranslate(self) -> None:
        self.retranslate_tabs()
        self.input.setPlaceholderText(f"{tr('engine console command')}, jump_to_level l02_garbage")

    def _submit(self) -> None:
        text = self.input.text().strip()
        if text:
            self.input.remember(text)
            self.command_entered.emit(text)
            self.input.clear()

    def append(self, text: str) -> None:
        # Keep the view pinned to the bottom only when it already was, so
        # scrolling back through the log is not fought by new lines.
        bar = self.output.verticalScrollBar()
        at_bottom = bar.value() >= bar.maximum() - 4
        self.output.appendPlainText(text)
        if at_bottom:
            bar.setValue(bar.maximum())
