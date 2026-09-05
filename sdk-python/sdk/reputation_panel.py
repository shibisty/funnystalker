"""Вкладка «Отношения»: таблица группировок, живая и на диске.

Отношение NPC к кому-либо движок складывает из пяти слагаемых
(`relation_registry.cpp`): личный goodwill, goodwill группировки к конкретному
персонажу, отношение группировки к группировке, репутация и ранг. Целой
фракцией разом управляет только третье — матрица `[communities_relations]` из
`config/creatures/game_relations.ltx`. Её и правим.

Живёт эта матрица в двух местах, и вкладка намеренно пишет в оба:

* `CHARACTER_COMMUNITY::m_relation_table` — статическая таблица, загруженная из
  ltx один раз при старте. Правка через `set_community_relation` действует
  сразу и ровно до конца процесса: в сейв она не попадает, потому что
  загружается не из сейва;
* сам ltx — это то, что прочитает следующий запуск.

Поэтому кнопок две, и они делают разное. «Применить» — сейчас, «Записать в
gamedata» — навсегда, с `.bak` рядом и кнопкой возврата.
"""

from __future__ import annotations

import re
from pathlib import Path

from PyQt6.QtCore import Qt
from PyQt6.QtGui import QBrush, QColor
from PyQt6.QtWidgets import (
    QGroupBox, QHBoxLayout, QHeaderView, QLabel, QPushButton, QTableWidget,
    QTableWidgetItem, QVBoxLayout, QWidget,
)

from . import backups
from .gamedata import config_root
from .i18n import tr
from .revert_bar import RevertBar

SECTION_RE = re.compile(r"^\s*\[([^\]]+)\]")
ROW_RE = re.compile(r"^(\s*)([A-Za-z_][\w]*)(\s*=\s*)(.*?)(\s*(?:;.*)?)$")

# Пороги из [game_relations]: attitude ниже -400 — враг, выше 500 — друг.
ENEMY_BELOW = -400
FRIEND_ABOVE = 500


def relations_file(gamedata) -> Path | None:
    root = config_root(gamedata)
    if root is None:
        return None
    path = root / "creatures" / "game_relations.ltx"
    return path if path.is_file() else None


class ReputationPanel(QWidget):
    def __init__(self, engine, parent=None) -> None:
        super().__init__(parent)
        self._engine = engine
        self._gamedata = None
        self._path: Path | None = None
        self._communities: list[str] = []
        self._loaded = False

        self.table = QTableWidget(0, 0)
        self.table.setEditTriggers(
            QTableWidget.EditTrigger.DoubleClicked | QTableWidget.EditTrigger.EditKeyPressed)
        self.table.itemChanged.connect(self._on_edited)
        self.table.horizontalHeader().setSectionResizeMode(
            QHeaderView.ResizeMode.ResizeToContents)

        self.btn_read = QPushButton(tr("Read from engine"))
        self.btn_read.setToolTip(tr("Fills the table with what the running game currently uses"))
        self.btn_read.clicked.connect(self._read_live)

        self.btn_apply = QPushButton(tr("Apply live"))
        self.btn_apply.setToolTip(tr("Takes effect at once, and only until the engine restarts"))
        self.btn_apply.clicked.connect(self._apply_live)

        self.btn_write = QPushButton(tr("Write to gamedata"))
        self.btn_write.setToolTip(tr("What the next start will read. Keeps a .bak"))
        self.btn_write.clicked.connect(self._write_file)

        buttons = QHBoxLayout()
        buttons.addWidget(self.btn_read)
        buttons.addWidget(self.btn_apply)
        buttons.addWidget(self.btn_write)
        buttons.addStretch(1)

        self.revert = RevertBar(on_reverted=self._reload)

        box = QGroupBox(tr("Community to community"))
        box_layout = QVBoxLayout(box)
        box_layout.addWidget(self._note(
            tr("Row is who feels, column is about whom. Below -400 is an enemy, "
               "above 500 a friend; the scale runs to +/-5000.")))
        box_layout.addLayout(buttons)
        box_layout.addWidget(self.table, 1)
        box_layout.addWidget(self.revert)

        self.status = QLabel()
        self.status.setWordWrap(True)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(8, 8, 8, 8)
        layout.addWidget(box, 1)
        layout.addWidget(self.status)

    @staticmethod
    def _note(text: str) -> QLabel:
        label = QLabel(text)
        label.setWordWrap(True)
        label.setEnabled(False)
        return label

    # -- жизненный цикл ----------------------------------------------------

    def showEvent(self, event):  # noqa: N802 - именование Qt
        super().showEvent(event)
        self._load()

    def set_engine(self, engine) -> None:
        self._engine = engine

    def set_gamedata(self, gamedata) -> None:
        self._gamedata = gamedata
        self._loaded = False
        self._path = relations_file(gamedata) if gamedata else None
        self.revert.set_paths([self._path] if self._path else [])
        if self.isVisible():
            self._load()

    def _reload(self) -> None:
        self._loaded = False
        self._load()

    # -- разбор ltx --------------------------------------------------------

    def _parse(self) -> tuple[list[str], dict[str, list[int]]] | None:
        """Имена группировок и матрица из ltx. Порядок колонок — порядок из
        `communities`, потому что именно в этом порядке движок их читает."""
        if self._path is None:
            return None
        try:
            text = self._path.read_text(encoding="cp1251", errors="replace")
        except OSError:
            return None

        names: list[str] = []
        matrix: dict[str, list[int]] = {}
        section = None
        for line in text.splitlines():
            header = SECTION_RE.match(line)
            if header:
                section = header.group(1).strip().lower()
                continue
            if section == "game_relations" and line.strip().lower().startswith("communities"):
                key, _, value = line.partition("=")
                if key.strip().lower() != "communities":
                    continue
                parts = [p.strip() for p in value.split(";")[0].split(",")]
                # "имя, id, имя, id, ..." — через одного числа.
                names = [p for i, p in enumerate(parts) if i % 2 == 0 and p]
            elif section == "communities_relations":
                row = ROW_RE.match(line)
                if not row:
                    continue
                values = []
                for cell in row.group(4).split(","):
                    cell = cell.strip()
                    try:
                        values.append(int(cell))
                    except ValueError:
                        values.append(0)
                matrix[row.group(2).strip().lower()] = values

        return (names, matrix) if names and matrix else None

    def _load(self) -> None:
        if self._loaded:
            return
        self._loaded = True

        parsed = self._parse()
        if parsed is None:
            self.status.setText(tr("game_relations.ltx not found in this resource set"))
            self.table.setRowCount(0)
            self.table.setColumnCount(0)
            return

        self._communities, matrix = parsed
        self._fill(matrix)
        self.revert.refresh()
        self.status.setText(str(self._path))

    def _fill(self, matrix: dict[str, list[int]]) -> None:
        names = self._communities
        self.table.blockSignals(True)
        self.table.setRowCount(len(names))
        self.table.setColumnCount(len(names))
        self.table.setHorizontalHeaderLabels(names)
        self.table.setVerticalHeaderLabels(names)
        for r, row_name in enumerate(names):
            values = matrix.get(row_name.lower(), [])
            for c in range(len(names)):
                value = values[c] if c < len(values) else 0
                self.table.setItem(r, c, self._cell(value))
        self.table.blockSignals(False)

    @staticmethod
    def _cell(value: int) -> QTableWidgetItem:
        item = QTableWidgetItem(str(value))
        item.setTextAlignment(Qt.AlignmentFlag.AlignRight | Qt.AlignmentFlag.AlignVCenter)
        if value <= ENEMY_BELOW:
            item.setForeground(QBrush(QColor(220, 110, 110)))
        elif value >= FRIEND_ABOVE:
            item.setForeground(QBrush(QColor(120, 200, 120)))
        return item

    def _on_edited(self, item: QTableWidgetItem) -> None:
        try:
            value = int(item.text().strip())
        except ValueError:
            value = 0
        self.table.blockSignals(True)
        self.table.setItem(item.row(), item.column(), self._cell(value))
        self.table.blockSignals(False)

    def _value(self, row: int, column: int) -> int:
        item = self.table.item(row, column)
        try:
            return int(item.text().strip()) if item else 0
        except ValueError:
            return 0

    # -- в движок ----------------------------------------------------------

    def _read_live(self) -> None:
        """Что игра использует прямо сейчас — не обязательно то же, что в файле:
        скрипты меняют отношения по ходу сюжета."""
        names = self._engine.community_list()
        if not names:
            self.status.setText(tr("needs a running level"))
            return

        self._communities = names
        matrix = {}
        for row_name in names:
            matrix[row_name.lower()] = [
                self._engine.community_relation(row_name, col) or 0 for col in names
            ]
        self._fill(matrix)
        self.status.setText(tr("read from the running engine"))

    def _apply_live(self) -> None:
        names = self._communities
        applied = 0
        for r, row_name in enumerate(names):
            for c, col_name in enumerate(names):
                if self._engine.set_community_relation(row_name, col_name, self._value(r, c)):
                    applied += 1
        self.status.setText(
            f"{applied} {tr('pairs applied - lasts until the engine restarts')}"
            if applied else tr("needs a running level"))

    # -- на диск -----------------------------------------------------------

    def _write_file(self) -> None:
        """Переписывает только числа в `[communities_relations]`.

        Не генерируем файл заново: там комментарии с шапкой таблицы, по которым
        её вообще можно читать глазами, и выравнивание в табуляциях. Меняем
        значения по месту, всё остальное остаётся байт в байт.
        """
        if self._path is None:
            return
        try:
            text = self._path.read_text(encoding="cp1251", errors="replace")
        except OSError:
            self.status.setText(tr("cannot read the file"))
            return

        names = self._communities
        index = {name.lower(): i for i, name in enumerate(names)}

        out = []
        section = None
        for line in text.splitlines():
            header = SECTION_RE.match(line)
            if header:
                section = header.group(1).strip().lower()
                out.append(line)
                continue
            if section != "communities_relations":
                out.append(line)
                continue
            row = ROW_RE.match(line)
            if not row or row.group(2).strip().lower() not in index:
                out.append(line)
                continue
            r = index[row.group(2).strip().lower()]
            values = ", ".join(f"{self._value(r, c):>6}" for c in range(len(names)))
            out.append(f"{row.group(1)}{row.group(2)}{row.group(3)}{values}{row.group(5)}")

        if backups.write_text(self._path, "\n".join(out) + "\n"):
            self.status.setText(f"{tr('written, original kept as')} "
                                f"{backups.backup_of(self._path).name}")
        else:
            self.status.setText(tr("could not write - no backup was made, so nothing was changed"))
        self.revert.refresh()

    def retranslate(self) -> None:
        self.btn_read.setText(tr("Read from engine"))
        self.btn_apply.setText(tr("Apply live"))
        self.btn_write.setText(tr("Write to gamedata"))
        self.revert.retranslate()
