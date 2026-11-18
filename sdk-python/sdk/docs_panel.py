"""Вкладка «Документация»: то, что мы уже написали, плюс Lua API игры.

Три источника, и все они уже есть на диске — ничего не нужно сочинять и нечему
устаревать отдельно от кода:

* `ENGINE-CHANGES.md` и `README.md` рядом с SDK — разбор каждой правки движка;
* `gamedata/scripts/lua_help.script` — автосгенерированный дамп всего, что игра
  выводит в Lua: классы, методы, сигнатуры. Это не документация в смысле
  объяснений, но это единственный список, который заведомо совпадает с
  движком, потому что порождён им;
* остальные `.script` набора — как справочник по тому, как эти функции
  применяются на практике.

Markdown рендерится встроенным в Qt конвертером, Lua показывается как есть.
"""

from __future__ import annotations

import re
from dataclasses import dataclass
from pathlib import Path

from PyQt6.QtCore import Qt
from PyQt6.QtGui import QFont
from PyQt6.QtWidgets import (
    QHBoxLayout, QLabel, QLineEdit, QListWidget, QListWidgetItem, QSplitter,
    QTextBrowser, QVBoxLayout, QWidget,
)

from . import datasets
from .i18n import tr
from .loading import Binding, BusyBar

# Заголовок в lua_help выглядит как `class object_binder {` или `function foo(...)`.
LUA_ENTRY = re.compile(r"^\s*(class|function|property|enum)\s+([A-Za-z_][\w:.]*)")


@dataclass
class Doc:
    title: str
    path: Path
    kind: str  # markdown | lua


class DocsPanel(QWidget):
    def __init__(self, sdk_dir: Path, parent=None) -> None:
        super().__init__(parent)
        self._sdk_dir = Path(sdk_dir)
        self._gamedata: Path | None = None
        self._docs: list[Doc] = []
        self._loaded = False

        self.filter = QLineEdit()
        self.filter.setPlaceholderText(tr("Filter documents"))
        self.filter.textChanged.connect(self._apply_filter)

        self.list = QListWidget()
        self.list.currentRowChanged.connect(self._show)

        left = QWidget()
        left_layout = QVBoxLayout(left)
        left_layout.setContentsMargins(0, 0, 0, 0)
        # net1412: список скриптов набора - в фоне и из кеша.
        self.busy = BusyBar()
        self._scripts: list[str] = []
        self._data = Binding(self, datasets.SCRIPTS, self._on_scripts, self.busy)
        left_layout.addWidget(self.filter)
        left_layout.addWidget(self.busy)
        left_layout.addWidget(self.list)

        self.view = QTextBrowser()
        self.view.setOpenExternalLinks(True)

        self.find = QLineEdit()
        self.find.setPlaceholderText(tr("Find in document (Enter for next)"))
        self.find.returnPressed.connect(self._find_next)

        right = QWidget()
        right_layout = QVBoxLayout(right)
        right_layout.setContentsMargins(0, 0, 0, 0)
        right_layout.addWidget(self.find)
        right_layout.addWidget(self.view)

        splitter = QSplitter(Qt.Orientation.Horizontal)
        splitter.addWidget(left)
        splitter.addWidget(right)
        splitter.setStretchFactor(1, 1)
        splitter.setSizes([220, 600])

        self.status = QLabel()
        self.status.setEnabled(False)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(6, 6, 6, 6)
        layout.addWidget(splitter, 1)
        layout.addWidget(self.status)

    def set_gamedata(self, gamedata) -> None:
        self._gamedata = Path(gamedata)
        self._loaded = False
        self._scripts = []
        self._data.set_gamedata(gamedata)

    def showEvent(self, event):  # noqa: N802 - именование Qt
        super().showEvent(event)
        self._load()

    # -- сбор --------------------------------------------------------------

    def _on_scripts(self, names) -> None:
        self._scripts = names
        self._loaded = False
        self._load()

    def _load(self) -> None:
        self._data.ensure()
        if self._loaded:
            return
        self._loaded = True

        self._docs.clear()

        # Все markdown рядом с SDK, а не два имени в коде: отчёты и разборы
        # добавляются по ходу дела, и каждый раз править список — гарантия, что
        # однажды забудем.
        titles = {
            "ENGINE-CHANGES.md": tr("Engine changes"),
            "README.md": tr("SDK overview"),
        }
        for path in sorted(self._sdk_dir.glob("*.md")):
            self._docs.append(Doc(titles.get(path.name, path.stem), path, "markdown"))

        if self._gamedata is not None:
            scripts = self._gamedata / "scripts"
            lua_help = scripts / "lua_help.script"
            if "lua_help.script" in self._scripts:
                self._docs.append(Doc(tr("Lua API (lua_help)"), lua_help, "lua"))

            # Остальные скрипты — по алфавиту, как справочник по практике.
            # Имена приходят из фонового чтения (datasets.SCRIPTS): до него
            # список показывает только документы SDK.
            for name in self._scripts:
                if name == "lua_help.script":
                    continue
                self._docs.append(Doc(name, scripts / name, "lua"))

        self._rebuild()

    def _rebuild(self) -> None:
        needle = self.filter.text().strip().lower()
        self.list.clear()
        shown = 0
        for index, doc in enumerate(self._docs):
            if needle and needle not in doc.title.lower():
                continue
            item = QListWidgetItem(doc.title)
            item.setData(Qt.ItemDataRole.UserRole, index)
            self.list.addItem(item)
            shown += 1
        self.status.setText(f"{shown} / {len(self._docs)}")

    def _apply_filter(self, _text: str) -> None:
        if self._loaded:
            self._rebuild()

    # -- показ -------------------------------------------------------------

    def _show(self, row: int) -> None:
        item = self.list.item(row)
        if item is None:
            return
        doc = self._docs[item.data(Qt.ItemDataRole.UserRole)]

        try:
            # Скрипты игры в cp1251, наши документы в utf-8. Пробуем по типу,
            # а не угадываем по содержимому.
            encoding = "utf-8" if doc.kind == "markdown" else "cp1251"
            text = doc.path.read_text(encoding=encoding, errors="replace")
        except OSError as exc:
            self.view.setPlainText(f"{doc.path}\n\n{exc}")
            return

        if doc.kind == "markdown":
            self.view.setFont(QFont())
            self.view.setMarkdown(text)
        else:
            font = QFont("Consolas")
            font.setStyleHint(QFont.StyleHint.Monospace)
            self.view.setFont(font)
            self.view.setPlainText(text)

        self.status.setText(str(doc.path))

    def _find_next(self) -> None:
        needle = self.find.text().strip()
        if not needle:
            return
        # Не нашли до конца — начинаем сначала: искать по кругу привычнее, чем
        # молча упереться в конец файла.
        if not self.view.find(needle):
            cursor = self.view.textCursor()
            cursor.movePosition(cursor.MoveOperation.Start)
            self.view.setTextCursor(cursor)
            self.view.find(needle)

    def retranslate(self) -> None:
        self.filter.setPlaceholderText(tr("Filter documents"))
        self.find.setPlaceholderText(tr("Find in document (Enter for next)"))
        self._loaded = False
