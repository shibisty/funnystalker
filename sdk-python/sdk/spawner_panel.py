"""Spawner: всё, что набор ресурсов умеет поставить в сцену.

Два способа поставить объект, и оба нужны. Перетаскиванием — когда место в
кадре выбирают глазами: тащат строку и отпускают там, где объекту стоять.
Enter — когда важно не место, а сам факт: объект появляется перед игроком, и
так же ставится десяток объектов сразу, если их выделить.

Список сгруппирован по типам. Плоский список из полутора тысяч строк —
это поиск по фильтру и ничего больше; группы дают то, ради чего сюда обычно и
заходят: посмотреть, что вообще бывает.

Вырезанного и мультиплеерного здесь нет. Отличить его можно по тому же
признаку, по которому его видит человек: у такой секции нет ни переведённого
названия, ни иконки в атласе инвентаря — движок её и не покажет нигде.

Отказы запоминаются. Заранее знать, что движок откажется спавнить секцию,
нельзя: это решает серверный класс, а в конфигах его нет. Зато первый же отказ
— достоверный ответ, и после него строка гасится и помечается.
"""

from __future__ import annotations

from PyQt6.QtCore import QMimeData, Qt, pyqtSignal
from PyQt6.QtGui import QColor, QDrag
from PyQt6.QtWidgets import (
    QAbstractItemView, QLabel, QLineEdit, QPushButton, QTreeWidget,
    QTreeWidgetItem, QVBoxLayout, QWidget,
)

from . import localization
from . import gamedata
from . import datasets
from .i18n import tr
from .icons import IconCache
from .loading import Binding, BusyBar
from .widgets import SECTION_MIME as MIME

# Группы по префиксу серверного класса. Порядок задаёт порядок на экране, а
# первое совпадение выигрывает — поэтому узкие префиксы стоят выше широких.
# Класс, не попавший никуда, уходит в «Прочее»: набор ресурсов длиннее любого
# нашего разбиения, и терять секцию молча нельзя.
GROUPS: tuple[tuple[str, tuple[str, ...]], ...] = (
    ("Weapons", ("WP_", "W_")),
    ("Ammo", ("AMMO",)),
    ("Artefacts", ("ARTEFACT", "SCRPTART")),
    ("Outfits", ("E_HLMET", "EQU_", "E_STLK")),
    ("Medicine and food", ("S_FOOD", "II_MEDKI", "II_BANDG", "II_ANTIR", "II_BOTTL")),
    ("Explosives", ("S_EXPLO", "G_FAKE", "G_F1_S", "G_RGD5")),
    ("Devices", ("D_PDA", "S_PDA", "DET_", "II_ATTCH", "II_DOCUM", "WP_SCOPE")),
    ("Stalkers", ("AI_STL", "SPC_RS")),
    ("Monsters", ("SM_",)),
    ("Anomalies", ("ZS_", "Z_")),
    ("Scene objects", ("O_", "ON_OFF")),
)


# Служебные записи среди живых: сам актёр, отряды (это не существо, а группа),
# визуалы и заготовки уровней. Спавнить их нельзя, а в списке они только мешают.
SERVICE_MARKS: tuple[str, ...] = (
    "_squad", "squad_", "_visual", "actor_", "_logic", "_respawn", "spawner",
)


def group_of(clsid: str) -> str:
    upper = (clsid or "").upper()
    for title, prefixes in GROUPS:
        if any(upper.startswith(p) for p in prefixes):
            return title
    return "Other"


class SpawnerPanel(QWidget):
    # Заспавнить выделенное перед игроком. Точку считает окно: только оно знает,
    # где камера и куда она смотрит.
    spawn_requested = pyqtSignal(list)

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self._gamedata = None
        self._sections = []
        self._labels: dict[str, str] = {}
        self._icons: IconCache | None = None
        self._loaded = False
        self._refused: set[str] = set()

        self.filter = QLineEdit()
        self.filter.setPlaceholderText(tr("filter by name or section"))
        self.filter.textChanged.connect(lambda _t: self._rebuild())

        self.tree = QTreeWidget()
        self.tree.setHeaderHidden(True)
        self.tree.setDragEnabled(True)
        self.tree.setDragDropMode(QAbstractItemView.DragDropMode.DragOnly)
        # Ctrl и Shift — множественный выбор: десяток предметов ставят одной
        # командой чаще, чем по одному.
        self.tree.setSelectionMode(QAbstractItemView.SelectionMode.ExtendedSelection)
        self.tree.startDrag = self._start_drag  # type: ignore[method-assign]
        self.tree.itemActivated.connect(lambda *_a: self._spawn_selected())

        self.button = QPushButton(tr("Spawn in front of the player"))
        self.button.clicked.connect(self._spawn_selected)

        self.count = QLabel()
        self.count.setStyleSheet("color: palette(mid);")

        # net1412: конфиги и иконки читаются в фоне и кешируются до изменения gamedata.
        self.busy = BusyBar()
        self.icon_busy = BusyBar()
        self._data = Binding(self, datasets.SECTIONS, self._on_sections, self.busy, self._on_failed)
        self._icon_data = Binding(self, datasets.ICONS, self._on_icons, self.icon_busy,
                                  text="unpacking item icons...")

        layout = QVBoxLayout(self)
        layout.setContentsMargins(8, 8, 8, 8)
        layout.addWidget(self.filter)
        layout.addWidget(self.busy)
        layout.addWidget(self.icon_busy)
        layout.addWidget(self.tree, 1)
        layout.addWidget(self.count)
        layout.addWidget(self.button)
        layout.addWidget(self._note(tr(
            "Enter or the button puts the selection in front of the player; "
            "dragging a row onto the viewport puts it where you drop it.")))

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
        self.tree.clear()
        self.count.setText("")
        self._data.set_gamedata(gamedata)
        self._icon_data.set_gamedata(None)   # иконки - после секций, см. _on_sections

    def showEvent(self, event):  # noqa: N802 - именование Qt
        super().showEvent(event)
        self._load()

    def _load(self) -> None:
        self._data.ensure()
        self._icon_data.ensure()

    def _on_sections(self, data) -> None:
        # Подписи приходят готовыми: перевод — это поиск по таблице строк, а
        # секций под полторы тысячи, и пересчёт на каждую букву в фильтре
        # подвешивал бы ввод.
        self._loaded = True
        self._labels = data["labels"]
        self._sections = [s for s in data["sections"] if self._is_real(s)]
        self._rebuild()
        # Список уже рабочий; иконки доедут следом и лягут на готовые строки.
        self._icon_data.set_gamedata(self._gamedata)

    def _on_failed(self, error) -> None:
        self.count.setText(f"{tr('could not read the resource set')}: {error}")

    def _on_icons(self, pixels) -> None:
        self._icons = IconCache(self._gamedata, pixels)
        for top in range(self.tree.topLevelItemCount()):
            head = self.tree.topLevelItem(top)
            for row in range(head.childCount()):
                item = head.child(row)
                icon = self._icons.by_name(item.data(0, Qt.ItemDataRole.UserRole))
                if icon is not None:
                    item.setIcon(0, icon)

    def _is_real(self, section) -> bool:
        """Есть ли этой секции место в игре, или она осталась от разработки.

        Правило разное для вещей и для живых, и это не каприз.

        У вещи признак ровно тот, по которому её отсутствие замечает человек:
        нет переведённого названия И нет иконки. Такую движок не покажет ни в
        инвентаре, ни в торговле - она либо вырезана, либо мультиплеерная.

        У монстра иконки нет никогда: он в инвентарь не кладётся. Судить его по
        тому же признаку - значит выкосить всех монстров и сталкеров разом, что
        первая версия этой проверки и сделала: из тысячи четырёхсот секций
        осталось триста пятьдесят, и ни одного живого среди них. Поэтому живым
        достаточно не быть служебной записью.
        """
        if section.group == "creature":
            return not any(mark in section.name for mark in SERVICE_MARKS)

        return gamedata.is_real(section, self._labels.get(section.name, ""))

    # -- список ------------------------------------------------------------

    def _rebuild(self) -> None:
        self.tree.clear()
        needle = self.filter.text().strip().lower()

        found = [s for s in self._sections
                 if not needle or needle in s.name.lower()
                 or needle in self._labels.get(s.name, "").lower()]

        buckets: dict[str, list] = {}
        for section in found:
            buckets.setdefault(group_of(section.clsid), []).append(section)

        order = [title for title, _ in GROUPS] + ["Other"]
        for title in order:
            items = buckets.get(title)
            if not items:
                continue
            head = QTreeWidgetItem(self.tree, [f"{tr(title)}  ({len(items)})"])
            head.setFlags(Qt.ItemFlag.ItemIsEnabled)   # заголовок не выбирается и не тащится
            for section in sorted(items, key=lambda s: self._labels.get(s.name, s.name)):
                self._row(head, section)
            # Раскрыт при поиске, свёрнут в покое: иначе полторы тысячи строк
            # разом сводят группировку на нет.
            head.setExpanded(bool(needle))

        self.count.setText(str(len(found)))

    def _row(self, parent: QTreeWidgetItem, section) -> QTreeWidgetItem:
        item = QTreeWidgetItem(parent, [self._labels.get(section.name, section.name)])
        item.setData(0, Qt.ItemDataRole.UserRole, section.name)

        if self._icons is not None and section.grid is not None:
            icon = self._icons.by_name(section.name)
            if icon is not None:
                item.setIcon(0, icon)

        if section.name in self._refused:
            item.setFlags(item.flags() & ~Qt.ItemFlag.ItemIsDragEnabled)
            item.setForeground(0, QColor(150, 90, 90))
            item.setToolTip(0, tr("the engine refused to spawn this section"))
        else:
            item.setToolTip(0, f"{section.name}   ({section.clsid})")
        return item

    def mark_refused(self, name: str) -> None:
        self._refused.add(name)
        self._rebuild()

    # -- спавн -------------------------------------------------------------

    def selected_sections(self) -> list[str]:
        out = []
        for item in self.tree.selectedItems():
            name = item.data(0, Qt.ItemDataRole.UserRole)
            if name and name not in self._refused:
                out.append(name)
        return out

    def _spawn_selected(self) -> None:
        sections = self.selected_sections()
        if sections:
            self.spawn_requested.emit(sections)

    def _start_drag(self, _actions) -> None:
        item = self.tree.currentItem()
        name = item.data(0, Qt.ItemDataRole.UserRole) if item else None
        if not name or name in self._refused:
            return
        payload = QMimeData()
        payload.setData(MIME, name.encode("utf-8"))
        drag = QDrag(self.tree)
        drag.setMimeData(payload)
        drag.exec(Qt.DropAction.CopyAction)

    def retranslate(self) -> None:
        self.filter.setPlaceholderText(tr("filter by name or section"))
        self.button.setText(tr("Spawn in front of the player"))
        self._rebuild()
