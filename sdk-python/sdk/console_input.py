"""Строка ввода консоли движка: автодополнение и история (net454).

- Автодополнение по первому слову - именам команд, которые движок отдаёт сам
  (xrsdk_console_list), а не списку, написанному здесь: тот бы отстал от
  первого переименования. Tab дописывает общий префикс, при одном варианте -
  имя целиком и пробел; список вариантов всплывает по мере набора.
- Подсказка под строкой: текущее значение набранной команды и её справка.
- Стрелки вверх/вниз листают прошлые команды; недописанная строка не теряется
  (уходит в черновик и возвращается стрелкой вниз). История переживает
  перезапуск SDK - лежит в settings.ini, ключ console/history.
"""

from __future__ import annotations

import json
import time

from PyQt6.QtCore import QEvent, QStringListModel, Qt, QTimer, pyqtSignal
from PyQt6.QtWidgets import QCompleter, QLineEdit

from . import settings as cfg

HISTORY_KEY = "console/history"
HISTORY_MAX = 200
LIST_TTL = 5.0  # с, через сколько перечитать значения команд у движка


class ConsoleInput(QLineEdit):
    """QLineEdit с историей и автодополнением команд консоли."""

    hint_changed = pyqtSignal(str)

    def __init__(self, engine=None, parent=None) -> None:
        super().__init__(parent)
        self._engine = engine
        self._commands: dict[str, tuple[str, str, str]] = {}  # имя -> (вид, значение, справка)
        self._loaded_at = 0.0
        self._eat_return = False  # QCompleter отдаёт Enter из списка ещё и строке - не выполнять

        self._settings = cfg.open_settings()
        self._history: list[str] = self._load_history()
        self._pos = len(self._history)  # == len - стоим на черновике
        self._draft = ""

        self._model = QStringListModel(self)
        self._completer = QCompleter(self._model, self)
        self._completer.setWidget(self)
        self._completer.setCaseSensitivity(Qt.CaseSensitivity.CaseInsensitive)
        self._completer.setFilterMode(Qt.MatchFlag.MatchStartsWith)
        self._completer.setCompletionMode(QCompleter.CompletionMode.PopupCompletion)
        self._completer.setMaxVisibleItems(12)
        self._completer.activated[str].connect(self._on_activated)

        self.textEdited.connect(self._on_edited)
        self.textChanged.connect(self._update_hint)

    # -- история -----------------------------------------------------------

    def _load_history(self) -> list[str]:
        raw = self._settings.value(HISTORY_KEY, "", str) or ""
        try:
            items = json.loads(raw) if raw else []
        except ValueError:
            items = []
        return [s for s in items if isinstance(s, str) and s][-HISTORY_MAX:]

    def remember(self, command: str) -> None:
        """Запомнить выполненную команду (повтор подряд не дублируется)."""
        command = command.strip()
        if command:
            if command in self._history:
                self._history.remove(command)  # поднимаем наверх, без дублей
            self._history.append(command)
            del self._history[:-HISTORY_MAX]
            self._settings.setValue(HISTORY_KEY, json.dumps(self._history, ensure_ascii=False))
        self._pos = len(self._history)
        self._draft = ""
        self._loaded_at = 0.0  # команда могла поменять значения - перечитать

    def _step_history(self, delta: int) -> None:
        if not self._history:
            return
        if self._pos == len(self._history):
            self._draft = self.text()
        pos = max(0, min(len(self._history), self._pos + delta))
        if pos == self._pos:
            return
        self._pos = pos
        self.setText(self._draft if pos == len(self._history) else self._history[pos])
        self.end(False)

    # -- список команд -----------------------------------------------------

    def refresh_commands(self, force: bool = False) -> None:
        if self._engine is None:
            return
        if not force and self._commands and time.monotonic() - self._loaded_at < LIST_TTL:
            return
        try:
            rows = self._engine.console_list()
        except Exception:  # движок ещё не поднят / DLL старая - работаем без списка
            rows = []
        if not rows:
            return
        self._commands = {name: (kind, value, info) for name, kind, value, info in rows}
        self._model.setStringList(sorted(self._commands, key=str.lower))
        self._loaded_at = time.monotonic()

    def _matches(self, prefix: str) -> list[str]:
        p = prefix.lower()
        return [n for n in self._model.stringList() if n.lower().startswith(p)]

    # -- автодополнение ----------------------------------------------------

    def _first_word(self) -> str | None:
        """Набираемое первое слово или None, если курсор уже за ним."""
        head = self.text()[:self.cursorPosition()]
        return None if (" " in head or not head) else head

    def _on_edited(self, _text: str) -> None:
        self._pos = len(self._history)  # правка - снова на черновике
        word = self._first_word()
        if word is None:
            self._completer.popup().hide()
            return
        self.refresh_commands()
        self._completer.setCompletionPrefix(word)
        if self._completer.completionCount() > 0 and word not in self._commands:
            self._completer.complete()
        else:
            self._completer.popup().hide()

    def _insert_command(self, name: str) -> None:
        rest = self.text().split(" ", 1)
        args = rest[1] if len(rest) > 1 else ""
        self.setText(f"{name} {args}")
        self.setCursorPosition(len(name) + 1)
        self._completer.popup().hide()

    def _on_activated(self, name: str) -> None:
        self._insert_command(name)
        # пересылка Enter строке (если Qt её делает) идёт в том же событии - флаг живёт до конца цикла событий
        self._eat_return = True
        QTimer.singleShot(0, self._clear_eat)

    def _clear_eat(self) -> None:
        self._eat_return = False

    def _tab_complete(self) -> None:
        word = self._first_word()
        if word is None:
            return
        self.refresh_commands()
        found = self._matches(word)
        if not found:
            return
        if len(found) == 1:
            self._insert_command(found[0])
            return
        # общий префикс без учёта регистра
        common = found[0]
        for name in found[1:]:
            i = 0
            while i < min(len(common), len(name)) and common[i].lower() == name[i].lower():
                i += 1
            common = common[:i]
        if len(common) > len(word):
            self.setText(common + self.text()[len(word):])
            self.setCursorPosition(len(common))
        self._completer.setCompletionPrefix(self._first_word() or common)
        self._completer.complete()

    def _update_hint(self, text: str) -> None:
        name = text.strip().split(" ", 1)[0] if text.strip() else ""
        info = self._commands.get(name)
        if info is None:
            self.hint_changed.emit("")
            return
        kind, value, help_text = info
        parts = [name]
        if value:
            parts.append(f"= {value}")
        if help_text and help_text != "(no arguments)":
            parts.append(f"  —  {help_text}")
        elif kind == "other":
            parts.append("  —  " + (help_text or "action"))
        self.hint_changed.emit(" ".join(parts))

    # -- клавиши -----------------------------------------------------------

    def focusInEvent(self, event):  # noqa: N802 - именование Qt
        super().focusInEvent(event)
        self.refresh_commands()
        self._update_hint(self.text())

    def event(self, event):  # noqa: N802
        # Tab Qt иначе отдаёт обходу фокуса - забираем под дополнение
        if event.type() == QEvent.Type.KeyPress and event.key() == Qt.Key.Key_Tab:
            self._tab_complete()
            return True
        return super().event(event)

    def keyPressEvent(self, event):  # noqa: N802
        popup = self._completer.popup()
        if popup.isVisible():
            if event.key() in (Qt.Key.Key_Return, Qt.Key.Key_Enter):
                index = popup.currentIndex()
                if index.isValid():
                    self._on_activated(index.data())
                    return
                popup.hide()
            elif event.key() == Qt.Key.Key_Escape:
                popup.hide()
                return
        else:
            eat, self._eat_return = self._eat_return, False
            if eat and event.key() in (Qt.Key.Key_Return, Qt.Key.Key_Enter):
                return  # этот Enter выбрал имя в списке, а не выполняет команду
            if event.key() == Qt.Key.Key_Up:
                self._step_history(-1)
                return
            if event.key() == Qt.Key.Key_Down:
                self._step_history(+1)
                return
            if event.key() == Qt.Key.Key_Escape and self.text():
                self.clear()
                self._pos = len(self._history)
                return
        super().keyPressEvent(event)
