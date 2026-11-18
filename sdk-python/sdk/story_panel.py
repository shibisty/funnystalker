"""Вкладка «Сюжет»: список диалогов и заданий набора.

Список здесь, в узкой панели, а сам диалог открывается вкладкой рядом с
движком — как и файлы. Причина та же: дерево фраз занимает ширину, а список
ищут глазами сбоку.
"""

from __future__ import annotations

from PyQt6.QtCore import Qt, pyqtSignal
from PyQt6.QtWidgets import (
    QComboBox, QHBoxLayout, QLabel, QLineEdit, QListWidget, QListWidgetItem,
    QVBoxLayout, QWidget,
)

from . import datasets
from .i18n import tr
from .loading import Binding, BusyBar


class StoryPanel(QWidget):
    # Что открыть вкладкой: («dialog» | «task», идентификатор).
    open_requested = pyqtSignal(str, str)

    LIMIT = 400

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self._gamedata = None
        self._loaded = False
        self._loader = None
        self._rows: list[tuple[str, str, str]] = []   # вид, id, подпись

        self.kind = QComboBox()
        self.kind.addItem(tr("Dialogs and tasks"), "")
        self.kind.addItem(tr("Dialogs"), "dialog")
        self.kind.addItem(tr("Tasks"), "task")
        self.kind.currentIndexChanged.connect(lambda _i: self._rebuild())

        self.filter = QLineEdit()
        self.filter.setPlaceholderText(tr("filter by id or text"))
        self.filter.textChanged.connect(lambda _t: self._rebuild())

        top = QHBoxLayout()
        top.addWidget(self.filter, 1)
        top.addWidget(self.kind)

        self.list = QListWidget()
        self.list.itemActivated.connect(self._activate)
        self.list.itemDoubleClicked.connect(self._activate)

        self.count = QLabel()
        self.count.setStyleSheet("color: palette(mid);")

        self.busy = BusyBar()
        self._data = Binding(self, datasets.STORY, self._on_loaded, self.busy, self._on_failed)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(8, 8, 8, 8)
        layout.addLayout(top)
        layout.addWidget(self.busy)
        layout.addWidget(self.list, 1)
        layout.addWidget(self.count)

    def set_gamedata(self, gamedata) -> None:
        self._gamedata = gamedata
        self._loaded = False
        self._rows = []
        self.list.clear()
        self._data.set_gamedata(gamedata)

    def showEvent(self, event):  # noqa: N802 - именование Qt
        super().showEvent(event)
        self._load()

    def _load(self) -> None:
        # Подписи собираются в фоне вместе с разбором (datasets.STORY): перевод —
        # это поиск по таблице строк, а строк тысячи. Здесь остаётся только заполнение.
        self._data.ensure()

    def _on_failed(self, error) -> None:
        self.count.setText(f"{tr('could not read the resource set')}: {error}")

    def _on_loaded(self, result) -> None:
        self._loaded = True
        self._rows = result
        self._rebuild()

    def _rebuild(self) -> None:
        self.list.clear()
        needle = self.filter.text().strip().lower()
        wanted = self.kind.currentData()

        found = [r for r in self._rows
                 if (not wanted or r[0] == wanted)
                 and (not needle or needle in r[2].lower())]

        for kind, ident, label in found[:self.LIMIT]:
            item = QListWidgetItem(("· " if kind == "task" else "  ") + label)
            item.setData(Qt.ItemDataRole.UserRole, (kind, ident))
            item.setToolTip(tr("Task") if kind == "task" else tr("Dialog"))
            self.list.addItem(item)

        self.count.setText(f"{min(len(found), self.LIMIT)} / {len(found)}"
                           if len(found) > self.LIMIT else str(len(found)))

    def _activate(self, item) -> None:
        payload = item.data(Qt.ItemDataRole.UserRole)
        if payload:
            self.open_requested.emit(*payload)

    def retranslate(self) -> None:
        self.filter.setPlaceholderText(tr("filter by id or text"))
