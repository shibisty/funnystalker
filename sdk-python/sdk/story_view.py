"""Просмотр одного диалога или задания — вкладкой рядом с движком.

Диалог в X-Ray это дерево, а не произвольный граф: у фразы есть список
`next`, и обход от корня даёт всю структуру. Поэтому и показывается деревом —
это не упрощение ради простоты, а точная форма данных.

Единственное, что деревом не выражается, — повторный вход в уже показанную
ветку. Такие места помечаются и дальше не раскрываются: иначе циклическая
ссылка развернулась бы в бесконечную глубину.
"""

from __future__ import annotations

from pathlib import Path

from PyQt6.QtCore import Qt, pyqtSignal
from PyQt6.QtGui import QColor
from PyQt6.QtWidgets import (
    QHBoxLayout, QLabel, QPushButton, QTreeWidget, QTreeWidgetItem, QVBoxLayout,
    QWidget,
)

from . import localization, story
from .i18n import tr

MAX_DEPTH = 64  # страховка на случай данных, которые нам ещё не встречались


class StoryView(QWidget):
    # Открыть исходный XML в редакторе.
    source_requested = pyqtSignal(str)

    def __init__(self, gamedata, kind: str, ident: str, parent=None) -> None:
        super().__init__(parent)
        self._gamedata = gamedata
        self.kind = kind
        self.ident = ident
        self._source: Path | None = None
        self._dialog = None

        self.title = QLabel(ident)
        self.title.setStyleSheet("font-weight: bold;")
        self.subtitle = QLabel()
        self.subtitle.setStyleSheet("color: palette(mid);")

        self.tree = QTreeWidget()
        self.tree.setHeaderLabels([tr("Phrase"), tr("id"), tr("Conditions and actions")])
        self.tree.setColumnWidth(0, 620)
        self.tree.setColumnWidth(1, 70)

        self.btn_source = QPushButton(tr("Open the source file"))
        self.btn_source.clicked.connect(self._open_source)
        # Не «раскрыть всё»: на диалоге в пятнадцать тысяч узлов это подвесило
        # бы окно ровно так же, как построение целиком.
        self.btn_expand = QPushButton(tr("Expand deeper"))
        self.btn_expand.clicked.connect(self._expand_more)

        buttons = QHBoxLayout()
        buttons.addWidget(self.btn_source)
        buttons.addWidget(self.btn_expand)
        buttons.addStretch(1)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(8, 8, 8, 8)
        layout.addWidget(self.title)
        layout.addWidget(self.subtitle)
        layout.addWidget(self.tree, 1)
        layout.addLayout(buttons)

        self._build()

    # -- построение --------------------------------------------------------

    def _text_of(self, key: str) -> str:
        if not key:
            return ""
        return localization.strings(self._gamedata).get(key, key)

    def _build(self) -> None:
        if self.kind == "task":
            self._build_task()
        else:
            self._build_dialog()

        self.btn_source.setEnabled(self._source is not None)
        if self._source is not None:
            self.subtitle.setText(str(self._source))

    def _build_task(self) -> None:
        task = next((t for t in story.scan_tasks(self._gamedata) if t.id == self.ident), None)
        if task is None:
            self.subtitle.setText(tr("not found in this resource set"))
            return

        self._source = task.source
        self.title.setText(f"{self._text_of(task.title)}    [{task.id}]")
        self.btn_expand.hide()

        for index, objective in enumerate(task.objectives, start=1):
            item = QTreeWidgetItem([self._text_of(objective), str(index), objective])
            self.tree.addTopLevelItem(item)
        self.tree.expandAll()

    def _build_dialog(self) -> None:
        dialog = next((d for d in story.scan_dialogs(self._gamedata) if d.id == self.ident), None)
        if dialog is None:
            self.subtitle.setText(tr("not found in this resource set"))
            return

        self._dialog = dialog
        self._source = dialog.source
        root = dialog.root
        if root is None:
            self.subtitle.setText(tr("the dialog has no phrases"))
            return

        # Ветки строятся при раскрытии, а не сразу.
        #
        # Дерево фраз обманчиво маленькое на вид: у одной и той же фразы бывает
        # много входов, и полный обход крупнейшего диалога Зова Припяти даёт
        # пятнадцать с половиной тысяч узлов при двух сотнях самих фраз.
        # Построить их разом — секунды замершего окна и мегабайты под виджеты,
        # из которых человек посмотрит десяток.
        self.tree.itemExpanded.connect(self._expand)
        self.tree.addTopLevelItem(self._node(root, frozenset(), 0))
        self.tree.expandToDepth(1)

    def _node(self, phrase, seen: frozenset, depth: int) -> QTreeWidgetItem:
        text = self._text_of(phrase.text)
        # Пустая фраза — не ошибка: так записывают ветвление по условию, где
        # реплики нет, а есть только переход.
        item = QTreeWidgetItem([text or tr("(no text - a branch by condition)"),
                                phrase.id, "; ".join(phrase.conditions)])
        if not text:
            item.setForeground(0, QColor(140, 140, 140))

        repeat = phrase.id in seen or depth >= MAX_DEPTH
        if repeat:
            item.setText(0, f"{item.text(0)}   {tr('(already shown above)')}")
            item.setForeground(0, QColor(180, 140, 90))
            return item

        if phrase.next:
            # Пустышка ради стрелки раскрытия; настоящих детей построит _expand.
            item.setData(0, Qt.ItemDataRole.UserRole, (phrase.id, seen, depth))
            item.addChild(QTreeWidgetItem([tr("...")]))
        return item

    def _expand(self, item: QTreeWidgetItem) -> None:
        payload = item.data(0, Qt.ItemDataRole.UserRole)
        if payload is None or self._dialog is None:
            return
        item.setData(0, Qt.ItemDataRole.UserRole, None)  # строим один раз
        item.takeChildren()

        phrase_id, seen, depth = payload
        phrase = self._dialog.phrases.get(phrase_id)
        if phrase is None:
            return

        seen = seen | {phrase_id}
        for next_id in phrase.next:
            child = self._dialog.phrases.get(next_id)
            if child is None:
                # Ссылка в никуда — в файлах игры такое встречается, и молчать
                # о ней хуже, чем показать.
                missing = QTreeWidgetItem([tr("missing phrase"), next_id, ""])
                missing.setForeground(0, QColor(200, 110, 110))
                item.addChild(missing)
                continue
            item.addChild(self._node(child, seen, depth + 1))

    def _expand_more(self) -> None:
        self._depth = min(getattr(self, "_depth", 1) + 1, 8)
        self.tree.expandToDepth(self._depth)

    def _open_source(self) -> None:
        if self._source is not None:
            self.source_requested.emit(str(self._source))

    def retranslate(self) -> None:
        self.btn_source.setText(tr("Open the source file"))
        self.btn_expand.setText(tr("Expand deeper"))
