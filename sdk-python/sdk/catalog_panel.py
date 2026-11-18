"""Каталог: всё, что набор ресурсов умеет поставить в сцену, с перетаскиванием.

Отличие от прочих списков — в том, откуда берётся точка. Кнопка «Заспавнить»
ставит объект туда, где стоит камера; сюда же приходят, когда место в кадре
выбирают глазами: тащат строку и отпускают там, где объекту стоять.

Почему список, а не дерево ресурсов: дерево показывает файлы, а спавн в движке
работает от секции конфига. Файл модели секцией не является, и «перетащить
model.ogf» без обёртки в класс не значит ничего.

Отказы запоминаются. Заранее знать, что движок откажется спавнить секцию,
нельзя: это решает серверный класс, а в конфигах его нет. Зато первый же отказ
— достоверный ответ, и после него строка гасится и помечается, чтобы вы не
пробовали второй раз.
"""

from __future__ import annotations

from PyQt6.QtCore import QMimeData, Qt
from PyQt6.QtGui import QColor, QDrag
from PyQt6.QtWidgets import (
    QAbstractItemView, QLabel, QLineEdit, QListWidget, QListWidgetItem,
    QVBoxLayout, QWidget,
)

from . import datasets
from .i18n import tr
from .icons import IconCache
from .loading import Binding, BusyBar

from .widgets import SECTION_MIME as MIME, fill_icons_later


class CatalogPanel(QWidget):
    LIMIT = 400  # больше в списке всё равно не просматривают

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self._gamedata = None
        self._sections = []
        self._labels: dict[str, str] = {}
        self._icons: IconCache | None = None
        self._icon_timer = None
        self._loaded = False
        self._refused: set[str] = set()

        self.filter = QLineEdit()
        self.filter.setPlaceholderText(tr("filter by name or section"))
        self.filter.textChanged.connect(lambda _t: self._rebuild())

        self.list = QListWidget()
        self.list.setDragEnabled(True)
        self.list.setDragDropMode(QAbstractItemView.DragDropMode.DragOnly)
        self.list.startDrag = self._start_drag  # type: ignore[method-assign]

        self.count = QLabel()
        self.count.setStyleSheet("color: palette(mid);")

        # net1412: чтение в фоне, кеш до изменения gamedata.
        self.busy = BusyBar()
        self._data = Binding(self, datasets.SECTIONS, self._on_sections, self.busy, self._on_failed)
        self._icon_data = Binding(self, datasets.ICONS, self._on_icons)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(8, 8, 8, 8)
        layout.addWidget(self.filter)
        layout.addWidget(self.busy)
        layout.addWidget(self.list, 1)
        layout.addWidget(self.count)
        layout.addWidget(self._note(
            tr("Drag a row onto the viewport: the object appears where you drop it.")))

    @staticmethod
    def _note(text: str) -> QLabel:
        label = QLabel(text)
        label.setWordWrap(True)
        label.setStyleSheet("color: palette(mid);")
        return label

    def set_gamedata(self, gamedata) -> None:
        self._gamedata = gamedata
        self._loaded = False
        self._sections = []
        self._labels = {}
        self._icons = None
        self._refused.clear()
        self.list.clear()
        self._data.set_gamedata(gamedata)
        self._icon_data.set_gamedata(None)

    def showEvent(self, event):  # noqa: N802 - именование Qt
        super().showEvent(event)
        self._load()

    def _load(self) -> None:
        self._data.ensure()
        self._icon_data.ensure()

    def _on_sections(self, data) -> None:
        self._loaded = True
        self._sections = data["sections"]
        self._labels = data["labels"]
        self._rebuild()
        self._icon_data.set_gamedata(self._gamedata)

    def _on_failed(self, error) -> None:
        self.count.setText(f"{tr('could not read the resource set')}: {error}")

    def _on_icons(self, pixels) -> None:
        self._icons = IconCache(self._gamedata, pixels)
        self._rebuild()

    # -- список ------------------------------------------------------------

    def _rebuild(self) -> None:
        self.list.clear()
        needle = self.filter.text().strip().lower()

        found = [s for s in self._sections
                 if not needle or needle in s.name.lower()
                 or needle in self._labels.get(s.name, "").lower()]
        shown = found[:self.LIMIT]
        for section in shown:
            self.list.addItem(self._row(section))

        # Иконки приезжают следом: распаковка куска атласа стоит миллисекунды,
        # и на четырёхстах строках это заметная пауза после каждой буквы в
        # фильтре. Сам список при этом уже рабочий.
        if self._icon_timer is not None:
            self._icon_timer.stop()   # предыдущий фильтр досылал иконки в список, которого больше нет
        if self._icons is not None:
            self._icon_timer = fill_icons_later(self.list, shown, self._icons)

        self.count.setText(f"{min(len(found), self.LIMIT)} / {len(found)}"
                           if len(found) > self.LIMIT else str(len(found)))

    def _row(self, section) -> QListWidgetItem:
        label = self._labels.get(section.name, section.name)
        mark = "· " if section.group == "creature" else "  "
        item = QListWidgetItem(f"{mark}{label}")
        item.setData(Qt.ItemDataRole.UserRole, section.name)

        if section.name in self._refused:
            # Гасим и говорим почему: строка остаётся видимой, но тащить её
            # больше не предлагаем.
            item.setFlags(item.flags() & ~Qt.ItemFlag.ItemIsDragEnabled)
            item.setForeground(QColor(150, 90, 90))
            item.setToolTip(tr("the engine refused to spawn this section"))
        else:
            item.setToolTip(f"{section.name}   ({section.clsid})")
        return item

    def mark_refused(self, name: str) -> None:
        """Движок отказался — запомнить и погасить строку."""
        self._refused.add(name)
        self._rebuild()

    # -- перетаскивание ----------------------------------------------------

    def _start_drag(self, _actions) -> None:
        item = self.list.currentItem()
        if item is None or not (item.flags() & Qt.ItemFlag.ItemIsDragEnabled):
            return

        payload = QMimeData()
        payload.setData(MIME, str(item.data(Qt.ItemDataRole.UserRole)).encode("utf-8"))

        drag = QDrag(self.list)
        drag.setMimeData(payload)
        icon = item.icon()
        if not icon.isNull():
            drag.setPixmap(icon.pixmap(32, 32))
        drag.exec(Qt.DropAction.CopyAction)

    def retranslate(self) -> None:
        self.filter.setPlaceholderText(tr("filter by name or section"))
