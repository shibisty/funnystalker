"""Разбор диалогов и заданий из gameplay/*.xml.

Регулярками, а не парсером XML, и это осознанно: файлы игры содержат директивы
`#include` прямо внутри корневого элемента, а такое не примет ни один
XML-разбор. Тем же способом здесь уже читаются таблицы переводов.

Кодировка windows-1251 — так их писали и так их читает движок.

Про озвучку: имя фразы с именем звукового файла не совпадает. Проверено на
Тени Чернобыля — из четырёхсот идентификаторов фраз не нашлось ни одного
одноимённого .ogg, потому что реплики диалогов лежат в human_01..03 и scenario
с собственными именами. Поэтому кнопки «проиграть фразу» здесь нет: она бы
работала в одном случае из ста.
"""

from __future__ import annotations

import re
from dataclasses import dataclass, field
from pathlib import Path

DIALOG_RE = re.compile(r'<dialog\s+id="([^"]+)"(.*?)</dialog>', re.S)
PHRASE_RE = re.compile(r'<phrase\s+id="([^"]+)"(.*?)</phrase>', re.S)
TEXT_RE = re.compile(r"<text\s*/>|<text>([^<]*)</text>")
NEXT_RE = re.compile(r"<next>([^<]*)</next>")
INFO_RE = re.compile(r"<(has_info|dont_has_info|give_info|disable_info)>([^<]*)</\1>")
ACTION_RE = re.compile(r"<(action|precondition)>([^<]*)</\1>")

TASK_RE = re.compile(r'<game_task\s+id="([^"]+)"(.*?)</game_task>', re.S)
TITLE_RE = re.compile(r"<title>([^<]*)</title>")
OBJECTIVE_RE = re.compile(r"<objective>(.*?)</objective>", re.S)


@dataclass
class Phrase:
    id: str
    text: str = ""                      # ключ перевода, не сам текст
    next: list[str] = field(default_factory=list)
    conditions: list[str] = field(default_factory=list)


@dataclass
class Dialog:
    id: str
    source: Path
    phrases: dict[str, Phrase] = field(default_factory=dict)

    @property
    def root(self) -> Phrase | None:
        """Фраза, с которой диалог начинается.

        В X-Ray это «0». Когда её нет — берём первую, на которую никто не
        ссылается: в правленых модами файлах нулевой фразы может не быть.
        """
        if "0" in self.phrases:
            return self.phrases["0"]
        referenced = {n for p in self.phrases.values() for n in p.next}
        for key, phrase in self.phrases.items():
            if key not in referenced:
                return phrase
        return next(iter(self.phrases.values()), None)


@dataclass
class Task:
    id: str
    source: Path
    title: str = ""
    objectives: list[str] = field(default_factory=list)


def _read(path: Path) -> str:
    try:
        return path.read_text(encoding="cp1251", errors="replace")
    except OSError:
        return ""


def _gameplay(gamedata) -> Path | None:
    for name in ("config", "configs"):
        folder = Path(gamedata) / name / "gameplay"
        if folder.is_dir():
            return folder
    return None


_dialog_cache: dict[str, list[Dialog]] = {}
_task_cache: dict[str, list[Task]] = {}


def scan_dialogs(gamedata) -> list[Dialog]:
    folder = _gameplay(gamedata)
    if folder is None:
        return []
    key = str(folder)
    if key in _dialog_cache:
        return _dialog_cache[key]

    found: list[Dialog] = []
    for path in sorted(folder.glob("*.xml")):
        text = _read(path)
        if "<dialog" not in text:
            continue
        for dialog_id, body in DIALOG_RE.findall(text):
            dialog = Dialog(dialog_id, path)
            for phrase_id, phrase_body in PHRASE_RE.findall(body):
                match = TEXT_RE.search(phrase_body)
                conditions = [f"{tag}: {value}" for tag, value in INFO_RE.findall(phrase_body)]
                conditions += [f"{tag}: {value}" for tag, value in ACTION_RE.findall(phrase_body)]
                dialog.phrases[phrase_id] = Phrase(
                    phrase_id,
                    (match.group(1) or "") if match else "",
                    NEXT_RE.findall(phrase_body),
                    conditions,
                )
            found.append(dialog)

    found.sort(key=lambda d: d.id)
    _dialog_cache[key] = found
    return found


# Зов Припяти хранит задания не в XML, а в конфигах: секция на задание, всё
# ведёт task_manager.script. Формат другой, смысл тот же - id, заголовок,
# описание, - поэтому читаем оба и складываем в один список.
TM_SECTION_RE = re.compile(r"^\s*\[([^\]]+)\]", re.M)
TM_FIELD_RE = re.compile(r"^\s*(title|descr)\s*=\s*([^;\r\n]*)", re.I)
# У значения бывает вид "{+info} строка, nil" - нам нужна сама строка.
TM_VALUE_RE = re.compile(r"(?:\{[^}]*\}|\([^)]*\))?\s*([A-Za-z_][\w.]*)")


def _tasks_from_ltx(gamedata) -> list[Task]:
    for name in ("config", "configs"):
        folder = Path(gamedata) / name / "misc"
        if folder.is_dir():
            break
    else:
        return []

    found: list[Task] = []
    for path in sorted(folder.glob("t*.ltx")):
        text = _read(path)
        if "title" not in text:
            continue

        current: Task | None = None
        for line in text.splitlines():
            header = TM_SECTION_RE.match(line)
            if header:
                if current is not None and (current.title or current.objectives):
                    found.append(current)
                current = Task(header.group(1).strip(), path)
                continue
            if current is None:
                continue

            field_match = TM_FIELD_RE.match(line)
            if not field_match:
                continue
            value = TM_VALUE_RE.search(field_match.group(2))
            if not value:
                continue
            if field_match.group(1).lower() == "title":
                current.title = value.group(1)
            else:
                current.objectives.append(value.group(1))

        if current is not None and (current.title or current.objectives):
            found.append(current)
    return found


def scan_tasks(gamedata) -> list[Task]:
    key = str(gamedata)
    if key in _task_cache:
        return _task_cache[key]

    folder = _gameplay(gamedata)
    if folder is None:
        _task_cache[key] = []
        return []

    found: list[Task] = []
    for path in sorted(folder.glob("*.xml")):
        text = _read(path)
        if "<game_task" not in text:
            continue
        for task_id, body in TASK_RE.findall(text):
            title = TITLE_RE.search(body)
            objectives = []
            for chunk in OBJECTIVE_RE.findall(body):
                match = TEXT_RE.search(chunk)
                if match and match.group(1):
                    objectives.append(match.group(1))
            found.append(Task(task_id, path, title.group(1) if title else "", objectives))

    found += _tasks_from_ltx(gamedata)
    found.sort(key=lambda t: t.id)
    _task_cache[key] = found
    return found


def forget() -> None:
    _dialog_cache.clear()
    _task_cache.clear()
