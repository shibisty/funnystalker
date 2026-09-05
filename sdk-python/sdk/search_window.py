"""Поиск по содержимому файлов набора ресурсов — отдельным окном и потоком.

Почему поток. gamedata — это от сорока до восьмидесяти тысяч файлов; полный
обход с чтением занимает десятки секунд. Сделать это в потоке интерфейса значит
заморозить и окно, и вьюпорт, а вьюпорт здесь — работающий движок, которому
каждый кадр нужен `xrsdk_frame`. Поэтому обход живёт в `QThread`, результаты
приходят сигналами пачками, а окно остаётся немодальным: можно искать и
одновременно летать камерой.

Почему не `grep`. Файлы набора в cp1251, регистр важен редко, а тип файла важен
почти всегда — искать `wpn_ak74` хочется в конфигах, а не в десяти мегабайтах
скомпилированных уровней. Всё это проще сделать здесь, чем объяснять внешней
программе, которой к тому же может не быть.
"""

from __future__ import annotations

import re
from pathlib import Path

from PyQt6.QtCore import Qt, QThread, pyqtSignal
from PyQt6.QtWidgets import (
    QCheckBox, QComboBox, QHBoxLayout, QHeaderView, QLabel, QLineEdit,
    QProgressBar, QPushButton, QTreeWidget, QTreeWidgetItem, QVBoxLayout, QWidget,
)

from . import filetypes
from .i18n import tr

# Читать целиком нечего: строка в тридцать мегабайт всё равно не покажется, а
# скомпилированные уровни попадают под поиск только по имени.
MAX_BYTES = 8 * 1024 * 1024
BATCH = 40


class SearchWorker(QThread):
    found = pyqtSignal(list)      # [(path, line_no, text)]
    progress = pyqtSignal(int, int)
    finished_with = pyqtSignal(int, int, bool)  # файлов просмотрено, совпадений, прерван

    def __init__(self, root: Path, needle: str, suffixes, regex: bool,
                 case_sensitive: bool, parent=None) -> None:
        super().__init__(parent)
        self._root = Path(root)
        self._needle = needle
        self._suffixes = tuple(s.lower() for s in suffixes)
        self._regex = regex
        self._case = case_sensitive
        self._stop = False

    def stop(self) -> None:
        self._stop = True

    def run(self) -> None:  # noqa: D401 - QThread
        flags = 0 if self._case else re.IGNORECASE
        try:
            pattern = re.compile(self._needle if self._regex else re.escape(self._needle), flags)
        except re.error as exc:
            self.finished_with.emit(0, 0, True)
            self.found.emit([("", 0, f"{tr('bad expression')}: {exc}")])
            return

        files = []
        for path in self._root.rglob("*"):
            if self._stop:
                break
            if not path.is_file():
                continue
            if self._suffixes and path.suffix.lower() not in self._suffixes:
                continue
            files.append(path)

        total = len(files)
        seen = 0
        hits = 0
        batch: list[tuple[str, int, str]] = []

        for path in files:
            if self._stop:
                break
            seen += 1
            if seen % 200 == 0:
                self.progress.emit(seen, total)

            try:
                if path.stat().st_size > MAX_BYTES:
                    continue
                # cp1251 с errors=replace: часть файлов набора бинарные, и
                # падать на них посреди обхода нельзя.
                text = path.read_text(encoding="cp1251", errors="replace")
            except OSError:
                continue

            for number, line in enumerate(text.splitlines(), start=1):
                if not pattern.search(line):
                    continue
                hits += 1
                batch.append((str(path), number, line.strip()[:400]))
                if len(batch) >= BATCH:
                    self.found.emit(batch)
                    batch = []
                # Один файл не должен утопить выдачу целиком.
                if number > 100000:
                    break

        if batch:
            self.found.emit(batch)
        self.progress.emit(seen, total)
        self.finished_with.emit(seen, hits, self._stop)


class SearchWindow(QWidget):
    """Немодальное окно. Держится ссылкой в главном окне, иначе Qt его закроет."""

    file_activated = pyqtSignal(str, int)

    def __init__(self, gamedata: Path, parent=None) -> None:
        super().__init__(parent, Qt.WindowType.Window)
        self._root = Path(gamedata)
        self._worker: SearchWorker | None = None

        self.needle = QLineEdit()
        self.needle.setPlaceholderText(tr("Text to find in the resource set"))
        self.needle.returnPressed.connect(self.start)

        self.kind = QComboBox()
        self.kind.addItem(tr("All types"), "")
        for kind in filetypes.KINDS:
            self.kind.addItem(filetypes.icon_for(kind), tr(kind.label), kind.key)
        # Конфиги первыми по умолчанию: девять поисков из десяти — по ним.
        self.kind.setCurrentIndex(1)

        self.regex = QCheckBox(tr("Regular expression"))
        self.case = QCheckBox(tr("Case sensitive"))

        self.btn_start = QPushButton(tr("Search"))
        self.btn_start.clicked.connect(self.start)
        self.btn_stop = QPushButton(tr("Stop"))
        self.btn_stop.clicked.connect(self.stop)
        self.btn_stop.setEnabled(False)

        top = QHBoxLayout()
        top.addWidget(self.needle, 1)
        top.addWidget(self.kind)
        top.addWidget(self.btn_start)
        top.addWidget(self.btn_stop)

        options = QHBoxLayout()
        options.addWidget(self.regex)
        options.addWidget(self.case)
        options.addStretch(1)

        self.results = QTreeWidget()
        self.results.setColumnCount(3)
        self.results.setHeaderLabels([tr("File"), tr("Line"), tr("Match")])
        self.results.header().setSectionResizeMode(2, QHeaderView.ResizeMode.Stretch)
        self.results.setRootIsDecorated(False)
        self.results.setUniformRowHeights(True)
        self.results.itemActivated.connect(self._activate)

        self.bar = QProgressBar()
        self.bar.setTextVisible(False)
        self.bar.hide()

        self.status = QLabel()
        self.status.setWordWrap(True)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(8, 8, 8, 8)
        layout.addLayout(top)
        layout.addLayout(options)
        layout.addWidget(self.results, 1)
        layout.addWidget(self.bar)
        layout.addWidget(self.status)

        self.retranslate()
        self.resize(980, 620)

    # -- жизненный цикл ----------------------------------------------------

    def set_gamedata(self, gamedata) -> None:
        self.stop()
        self._root = Path(gamedata)
        self.retranslate()

    def closeEvent(self, event):  # noqa: N802 - именование Qt
        self.stop()
        super().closeEvent(event)

    # -- поиск -------------------------------------------------------------

    def start(self) -> None:
        needle = self.needle.text()
        if not needle.strip():
            return
        self.stop()

        self.results.clear()
        self.bar.setRange(0, 0)
        self.bar.show()
        self.btn_stop.setEnabled(True)
        self.btn_start.setEnabled(False)
        self.status.setText(tr("Walking the resource set..."))

        key = self.kind.currentData() or ""
        kind = filetypes.kind_by_key(key) if key else None

        self._worker = SearchWorker(self._root, needle,
                                    kind.suffixes if kind else (),
                                    self.regex.isChecked(), self.case.isChecked(), self)
        self._worker.found.connect(self._add_rows)
        self._worker.progress.connect(self._on_progress)
        self._worker.finished_with.connect(self._on_finished)
        self._worker.start()

    def stop(self) -> None:
        if self._worker is None:
            return
        self._worker.stop()
        self._worker.wait(3000)
        self._worker = None
        self.btn_stop.setEnabled(False)
        self.btn_start.setEnabled(True)
        self.bar.hide()

    def _on_progress(self, seen: int, total: int) -> None:
        if total:
            self.bar.setRange(0, total)
            self.bar.setValue(seen)

    def _add_rows(self, rows: list) -> None:
        for path, number, text in rows:
            item = QTreeWidgetItem([Path(path).name if path else "", str(number) if number else "", text])
            if path:
                item.setIcon(0, filetypes.icon_for_name(Path(path).name))
                item.setToolTip(0, path)
                item.setData(0, Qt.ItemDataRole.UserRole, (path, number))
            self.results.addTopLevelItem(item)
        self.results.resizeColumnToContents(0)
        self.results.resizeColumnToContents(1)

    def _on_finished(self, seen: int, hits: int, stopped: bool) -> None:
        self.btn_stop.setEnabled(False)
        self.btn_start.setEnabled(True)
        self.bar.hide()
        self._worker = None
        note = tr("stopped") if stopped else tr("done")
        self.status.setText(f"{note}: {hits} {tr('matches in')} {seen} {tr('files')}")

    def _activate(self, item: QTreeWidgetItem, _column: int) -> None:
        data = item.data(0, Qt.ItemDataRole.UserRole)
        if data:
            self.file_activated.emit(data[0], data[1])

    def retranslate(self) -> None:
        self.setWindowTitle(f"{tr('Search')} — {self._root}")
        self.needle.setPlaceholderText(tr("Text to find in the resource set"))
        self.btn_start.setText(tr("Search"))
        self.btn_stop.setText(tr("Stop"))
        self.regex.setText(tr("Regular expression"))
        self.case.setText(tr("Case sensitive"))
        self.results.setHeaderLabels([tr("File"), tr("Line"), tr("Match")])
        self.kind.setItemText(0, tr("All types"))
        for index, kind in enumerate(filetypes.KINDS, start=1):
            self.kind.setItemText(index, tr(kind.label))
