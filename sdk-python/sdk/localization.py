"""Язык игры, переводы названий и иконки предметов.

Три вещи, которые лежат рядом и нужны вместе:

* **язык.** `configs/localization.ltx`, секция `[string_table]`, строка
  `language`. Движок читает её один раз при старте (`CStringTable::Init`),
  поэтому смена языка требует перезапуска движка — но не программы;
* **переводы.** `configs/text/<язык>/*.xml` (в Тени Чернобыля часть файлов
  лежит ещё и прямо в `text/`), формат `<string id="..."><text>...</text>`.
  Секция предмета ссылается на такой id через `inv_name`;
* **иконки.** Один атлас `textures/ui/ui_icon_equipment.dds`, прямоугольник
  задаётся в `inv_grid_*` в клетках по 50 пикселей.

Разбор xml здесь регулярным выражением, а не парсером, и это осознанно: файлы
переводов у всех трёх игр местами невалидны (голые `&`, незакрытые теги), и
строгий парсер спотыкается на первом же таком файле, теряя весь остальной.
"""

from __future__ import annotations

import re
from pathlib import Path

from . import backups
from .gamedata import Section, config_root

# Коды интерфейса SDK -> папки языка в gamedata.
# Код языка интерфейса -> имена папок под `config/text` в порядке предпочтения.
# Вариантов по нескольку не от хорошей жизни: чешский в Чистом небе называется
# `cz`, а в Зове Припяти `cze`, и это единственный способ не заводить отдельную
# таблицу на каждую часть серии.
#
# Набор взят объединением трёх игр: Тень Чернобыля идёт только с `rus`, Зов
# Припяти добавляет eng, ger, pol, ukr, cze, а Чистое небо - ещё французский,
# итальянский, испанский и венгерский. Языка, которого нет ни в одной, здесь
# быть не должно: выбор, ведущий в пустой интерфейс игры, хуже отсутствия
# выбора.
GAME_LANGUAGE: dict[str, tuple[str, ...]] = {
    "ru": ("rus",),
    "en": ("eng",),
    "uk": ("ukr",),
    "pl": ("pol",),
    "de": ("ger",),
    "cs": ("cze", "cz"),
    "fr": ("fra",),
    "it": ("ita",),
    "es": ("spa",),
    "hu": ("hg",),
}


def game_folder(gamedata, code: str) -> str:
    """Как называется папка этого языка ИМЕННО в этом наборе ресурсов."""
    names = set(available_languages(gamedata))
    for candidate in GAME_LANGUAGE.get(code, ()):
        if candidate in names:
            return candidate
    return ""

STRING_RE = re.compile(
    r"<string\s+id\s*=\s*\"([^\"]+)\"\s*>\s*<text>(.*?)</text>", re.S | re.I)
MARKUP_RE = re.compile(r"%c\[[^\]]*\]|\\n|%s|%[cn]")

# Клетка атласа инвентаря: INV_GRID_WIDTH в движке. В конфигах рядом лежит
# комментарий про 64x64 — он неверен, проверено кадрированием wpn_ak74.
CELL = 50

_strings_cache: dict[str, dict[str, str]] = {}
_names_cache: dict[str, dict[str, str]] = {}
_language_cache: dict[str, str] = {}


# -- язык ------------------------------------------------------------------

def localization_file(gamedata) -> Path | None:
    root = config_root(gamedata)
    if root is None:
        return None
    path = root / "localization.ltx"
    return path if path.is_file() else None


def game_language(gamedata) -> str:
    """Язык набора из localization.ltx. Кешируется по пути.

    Кеш здесь не роскошь. Эту функцию зовёт strings() — чтобы построить ключ
    своего кеша, — а strings() зовётся на каждое переводимое имя. Без кеша
    подписи к тысяче с лишним секций Зова Припяти означали тысячу с лишним
    чтений одного и того же файла: двадцать шесть секунд на построение списка,
    который должен появляться мгновенно.
    """
    key = str(gamedata)
    if key in _language_cache:
        return _language_cache[key]

    path = localization_file(gamedata)
    language = ""
    if path is not None:
        try:
            text = path.read_text(encoding="cp1251", errors="replace")
            match = re.search(r"^\s*language\s*=\s*([^;\r\n]*)", text, re.M | re.I)
            language = match.group(1).strip() if match else ""
        except OSError:
            language = ""

    _language_cache[key] = language
    return language


def available_languages(gamedata) -> list[str]:
    """Папки под `text/`. Языка без файлов не бывает, поэтому список — с диска."""
    root = config_root(gamedata)
    if root is None:
        return []
    text_dir = root / "text"
    if not text_dir.is_dir():
        return []
    names = sorted(p.name for p in text_dir.iterdir() if p.is_dir() and p.name != "map_desc")
    current = game_language(gamedata)
    if current and current not in names:
        names.append(current)
    return names


def set_game_language(gamedata, language: str) -> bool:
    """Меняет язык в `localization.ltx`. Рядом остаётся `.bak`.

    Возвращает False, если файла нет или для такого языка нет папки с текстами:
    молча переключиться на несуществующий язык — это пустые строки во всём
    интерфейсе игры и час на выяснение, почему.
    """
    path = localization_file(gamedata)
    if path is None or not language:
        return False
    root = config_root(gamedata)
    if root is not None and not (root / "text" / language).is_dir():
        return False

    try:
        text = path.read_text(encoding="cp1251", errors="replace")
    except OSError:
        return False

    new, count = re.subn(r"^(\s*language\s*=\s*)[^;\r\n]*",
                         lambda m: m.group(1) + language, text, count=1, flags=re.M | re.I)
    if count == 0:
        return False
    if new == text:
        return True
    return backups.write_text(path, new)


# -- переводы --------------------------------------------------------------

def strings(gamedata) -> dict[str, str]:
    """id -> текст для текущего языка набора. Кешируется по языку и пути."""
    root = config_root(gamedata)
    if root is None:
        return {}

    language = game_language(gamedata)
    key = f"{root}|{language}"
    if key in _strings_cache:
        return _strings_cache[key]

    table: dict[str, str] = {}
    text_dir = root / "text"
    # Сначала общий каталог (так лежит часть файлов Тени Чернобыля), потом
    # каталог языка — он должен побеждать.
    for folder in (text_dir, text_dir / language):
        if not folder.is_dir():
            continue
        for path in sorted(folder.glob("*.xml")):
            try:
                raw = path.read_text(encoding="cp1251", errors="replace")
            except OSError:
                continue
            for ident, value in STRING_RE.findall(raw):
                table[ident.strip()] = MARKUP_RE.sub(" ", value).strip()

    _strings_cache[key] = table
    return table


def display_name(gamedata, section: Section) -> str:
    """Читаемое имя предмета или сама секция, если перевода нет."""
    if not section.inv_name:
        return section.name
    return strings(gamedata).get(section.inv_name, section.name)


def labelled(gamedata, section: Section) -> str:
    """«АК-74  ·  wpn_ak74» — имя для человека и секция для движка."""
    name = display_name(gamedata, section)
    return section.name if name == section.name else f"{name}  ·  {section.name}"


# -- иконки ----------------------------------------------------------------

def atlas_path(gamedata) -> Path | None:
    path = Path(gamedata) / "textures" / "ui" / "ui_icon_equipment.dds"
    return path if path.is_file() else None


def icon_rect(section: Section) -> tuple[int, int, int, int] | None:
    """Прямоугольник иконки в пикселях атласа."""
    if not section.grid:
        return None
    x, y, width, height = section.grid
    if width <= 0 or height <= 0:
        return None
    return x * CELL, y * CELL, width * CELL, height * CELL


def forget(gamedata=None) -> None:
    """Сбрасывает кеши — после смены языка тексты другие."""
    _strings_cache.clear()
    _names_cache.clear()
    _language_cache.clear()
