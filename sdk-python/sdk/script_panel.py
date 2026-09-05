"""Вкладка «Скрипты»: правка .script прямо на месте и прогон кусков в движке.

Смысл не в том, чтобы заменить нормальный редактор, а в том, чтобы не выходить
из программы ради одной строки. Постановка кадра постоянно упирается в скрипт:
надо посмотреть, что делает схема, поправить число, попробовать выражение на
живом уровне. Переключение в чужой редактор и обратно стоит дороже самой правки.

Запуск идёт через run_string — тот же канал, которым пользуется консоль
движка. Это значит: выполняется в состоянии загруженного уровня, видит db.actor
и всё остальное, и ошибка Lua приходит строкой в лог, а не роняет процесс.

Правило резервных копий то же, что и везде: перед первой записью рядом ложится
.bak, и есть кнопка вернуть как было.
"""

from __future__ import annotations

from pathlib import Path

from PyQt6.QtCore import QRegularExpression, Qt
from PyQt6.QtGui import QColor, QFont, QSyntaxHighlighter, QTextCharFormat
from PyQt6.QtWidgets import (
    QHBoxLayout, QLabel, QMessageBox, QPlainTextEdit, QPushButton, QVBoxLayout,
    QWidget,
)

from . import backups
from .i18n import tr

# Ключевые слова Lua 5.1 — на нём и написаны скрипты игры.
KEYWORDS = (
    "and", "break", "do", "else", "elseif", "end", "false", "for", "function",
    "if", "in", "local", "nil", "not", "or", "repeat", "return", "then",
    "true", "until", "while",
)

# Имена, которые в скриптах игры значат больше остальных: по ним взгляд и
# цепляется, когда ищешь, откуда схема берёт объект.
GAME_WORDS = ("alife", "db", "level", "game", "self", "obj", "npc", "actor")


class LuaHighlighter(QSyntaxHighlighter):
    """Подсветка Lua. Ровно четыре правила — больше глазу и не нужно.

    Порядок важен: комментарии и строки идут последними и перекрывают всё, что
    попало внутрь них. Иначе `-- if` красится как ключевое слово.
    """

    def __init__(self, document) -> None:
        super().__init__(document)

        def style(colour: str, bold: bool = False, italic: bool = False) -> QTextCharFormat:
            fmt = QTextCharFormat()
            fmt.setForeground(QColor(colour))
            if bold:
                fmt.setFontWeight(QFont.Weight.Bold)
            fmt.setFontItalic(italic)
            return fmt

        self._rules = []
        keywords = "|".join(KEYWORDS)
        self._rules.append((QRegularExpression(rf"\b({keywords})\b"), style("#5cb0f0", True)))
        self._rules.append((QRegularExpression(r"\b\d+(\.\d+)?\b"), style("#d6a05a")))
        self._rules.append((QRegularExpression(rf"\b({'|'.join(GAME_WORDS)})\b"), style("#8fd07a")))
        self._rules.append((QRegularExpression(r"\bfunction\s+([\w.:]+)"), style("#e0c060", True)))
        # Последними — они выигрывают.
        self._rules.append((QRegularExpression(r'"[^"\n]*"|\'[^\'\n]*\''), style("#c98a6a")))
        self._rules.append((QRegularExpression(r"--[^\n]*"), style("#6a7a6a", italic=True)))

    def highlightBlock(self, text: str) -> None:  # noqa: N802 - именование Qt
        for pattern, fmt in self._rules:
            it = pattern.globalMatch(text)
            while it.hasNext():
                match = it.next()
                self.setFormat(match.capturedStart(), match.capturedLength(), fmt)


class ScriptPanel(QWidget):
    def __init__(self, engine, parent=None) -> None:
        super().__init__(parent)
        self._engine = engine
        self._path: Path | None = None
        self._modified = False

        self.title = QLabel(tr("Open a .script from the resource tree"))
        self.title.setStyleSheet("color: palette(mid);")

        self.editor = QPlainTextEdit()
        self.editor.setLineWrapMode(QPlainTextEdit.LineWrapMode.NoWrap)
        self.editor.setTabStopDistance(32)
        font = QFont("Consolas")
        font.setStyleHint(QFont.StyleHint.Monospace)
        font.setPointSize(10)
        self.editor.setFont(font)
        self.highlighter = LuaHighlighter(self.editor.document())
        self.editor.textChanged.connect(self._on_changed)

        self.btn_save = QPushButton(tr("Save"))
        self.btn_save.clicked.connect(self._save)
        self.btn_revert = QPushButton(tr("Revert to default"))
        self.btn_revert.setToolTip(tr("Restores the file from the .bak made before the first save"))
        self.btn_revert.clicked.connect(self._revert)
        self.btn_run = QPushButton(tr("Run selection"))
        self.btn_run.setToolTip(
            tr("Runs the selected text, or the whole file when nothing is selected"))
        self.btn_run.clicked.connect(self._run)

        buttons = QHBoxLayout()
        buttons.addWidget(self.btn_save)
        buttons.addWidget(self.btn_revert)
        buttons.addStretch(1)
        buttons.addWidget(self.btn_run)

        self.status = QLabel()
        self.status.setWordWrap(True)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(8, 8, 8, 8)
        layout.addWidget(self.title)
        layout.addWidget(self.editor, 1)
        layout.addLayout(buttons)
        layout.addWidget(self.status)

        self._set_enabled(False)

    # -- служебное ---------------------------------------------------------

    def set_engine(self, engine) -> None:
        self._engine = engine

    def _set_enabled(self, on: bool) -> None:
        for widget in (self.editor, self.btn_save, self.btn_revert, self.btn_run):
            widget.setEnabled(on)

    @property
    def path(self) -> Path | None:
        return self._path

    @property
    def modified(self) -> bool:
        return self._modified

    def _on_changed(self) -> None:
        self._modified = True
        if self._path is not None:
            self.title.setText(f"{self._path.name} *")

    # -- файл --------------------------------------------------------------

    def open(self, path) -> bool:
        """Открыть файл. Кодировка cp1251 — в ней написаны скрипты игры."""
        path = Path(path)
        try:
            text = path.read_text(encoding="cp1251", errors="replace")
        except OSError as error:
            self.status.setText(f"{path.name}: {error}")
            return False

        self._path = path
        self.editor.blockSignals(True)
        self.editor.setPlainText(text)
        self.editor.blockSignals(False)
        self._modified = False
        self.title.setText(str(path))
        self._set_enabled(True)
        self.btn_revert.setEnabled(backups.has_backup(path))
        self.status.setText("")

        # Подсветка Lua только для Lua: в .ltx и .xml она красит случайные слова.
        self.highlighter.setDocument(
            self.editor.document() if path.suffix.lower() in (".script", ".lua") else None)
        # Запуск через run_string имеет смысл тоже только для Lua.
        self.btn_run.setVisible(path.suffix.lower() in (".script", ".lua"))
        return True

    def _save(self) -> None:
        if self._path is None:
            return
        # write_text сам заводит .bak и отказывается писать, если не смог:
        # потерять оригинал скрипта из-за неудачной копии — худший исход.
        if backups.write_text(self._path, self.editor.toPlainText()):
            self._modified = False
            self.title.setText(str(self._path))
            self.btn_revert.setEnabled(True)
            self.status.setText(tr("saved, a .bak is next to it"))
        else:
            self.status.setText(tr("could not write the file"))

    def _revert(self) -> None:
        if self._path is None or not backups.has_backup(self._path):
            return
        answer = QMessageBox.question(
            self, tr("Revert to default"),
            f"{self._path.name}: {tr('discard changes and restore from .bak?')}")
        if answer != QMessageBox.StandardButton.Yes:
            return
        if backups.revert(self._path):
            self.open(self._path)
            self.status.setText(tr("restored from .bak"))
        else:
            self.status.setText(tr("could not restore"))

    # -- запуск ------------------------------------------------------------

    def _run(self) -> None:
        cursor = self.editor.textCursor()
        chunk = cursor.selectedText() if cursor.hasSelection() else self.editor.toPlainText()

        # selectedText отдаёт разделители строк как U+2029, а не \n: без замены
        # LuaJIT видит один длинный комментарий после первого же «--».
        chunk = chunk.replace("\u2029", "\n").strip()
        if not chunk:
            return

        if self._engine.lua(chunk):
            self.status.setText(tr("sent to the engine - errors go to the console"))
        else:
            self.status.setText(tr("needs a running level"))

    def retranslate(self) -> None:
        self.btn_save.setText(tr("Save"))
        self.btn_revert.setText(tr("Revert to default"))
        self.btn_run.setText(tr("Run selection"))
        if self._path is None:
            self.title.setText(tr("Open a .script from the resource tree"))
